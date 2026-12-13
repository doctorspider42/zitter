"""Exercise atomic, content-addressed workspace saves with over 16 MiB of pins."""
import argparse
import hashlib
from http.server import ThreadingHTTPServer
import json
from pathlib import Path
import sys
import threading

from verify_content_automation import temporary_workspace
from verify_content_workspace_session import (MARKER, SESSION_FILE, WINDOWS_LOCAL_STATE,
                                              WorkspaceFixture, launch, new_wrapped_windows_key,
                                              require_rejection, seed_session)
from windows_test_desktop import parse_probe_args


def seed_large_session(root, origin, *, blank_tabs=False):
    session = seed_session(origin)
    index = root / SESSION_FILE
    directory = root / (SESSION_FILE + ".parts")
    directory.mkdir()
    (root / WINDOWS_LOCAL_STATE).write_text(json.dumps({
        "os_crypt": {"encrypted_key": new_wrapped_windows_key()}}), encoding="utf-8")
    references = session["session_parts_v1"] = {}
    for profile in ("work", "personal"):
        entry = session.pop(profile)
        if blank_tabs:
            entry.update(active=0, tabs=[{"title": "", "url": ""}])
        entry["pins"] = [dict(id=f"pin-{i}", title=f"Pin {i}", parent_id="", folder=False,
                              profile_pin=False, url=f"{origin}/{profile}/{i}/" + "a" * 30000)
                         for i in range(300)]
        data = json.dumps(entry).encode()
        digest = hashlib.sha256(data).hexdigest().upper()
        (directory / digest).write_bytes(data)
        references[profile] = digest
    index.write_text(json.dumps(session), encoding="utf-8")
    return index, directory


def verify(exe, server, root):
    origin = f"http://127.0.0.1:{server.server_port}"
    index, directory = seed_large_session(root, origin)
    previous = {}
    for reopening in (False, True):
        server.requests = []
        server.reopening = reopening
        result = launch(exe, root, origin)
        if result.returncode or MARKER not in result.stdout:
            raise RuntimeError(f"Large session failed: {result.stdout} {result.stderr}")
        references = json.loads(index.read_bytes())["session_parts_v1"]
        sizes = 0
        current = {}
        for profile in ("work", "personal"):
            part = directory / references[profile]
            data = part.read_bytes()
            sizes += len(data)
            assert hashlib.sha256(data).hexdigest().upper() == part.name
            assert len(json.loads(data)["pins"]) == 300
            current[profile] = (part.name, part.stat().st_mtime_ns)
        assert sizes > 16 * 1024 * 1024
        assert set(p.name for p in directory.iterdir()) == set(references.values())
        if reopening:
            assert previous == current, "Unchanged workspace parts were rewritten"
        previous = current
    original = index.read_bytes()
    part = directory / references["work"]
    server.requests = []
    # Matching hashes do not make a malformed local pin acceptable. This
    # covers the modern format without legacy favorites mixed into the list.
    invalid = json.loads(part.read_bytes())
    invalid["pins"][-1]["url"] = "https://user@example.invalid/"
    encoded = json.dumps(invalid).encode()
    digest = hashlib.sha256(encoded).hexdigest().upper()
    (directory / digest).write_bytes(encoded)
    malformed = json.loads(original)
    malformed["session_parts_v1"]["work"] = digest
    index.write_text(json.dumps(malformed), encoding="utf-8")
    require_rejection(launch(exe, root, origin), "Invalid Content workspace session")
    assert not server.requests and json.loads(index.read_bytes()) == malformed
    index.write_bytes(original)
    part.write_bytes(part.read_bytes() + b" ")
    require_rejection(launch(exe, root, origin), "Invalid Content workspace session")
    part.unlink()
    require_rejection(launch(exe, root, origin), "Invalid Content workspace session")
    assert not server.requests and index.read_bytes() == original


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    args = parse_probe_args(parser, __file__)
    if sys.platform != "win32":
        parser.error("requires Windows")
    with ThreadingHTTPServer(("127.0.0.1", 0), WorkspaceFixture) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with temporary_workspace() as folder:
                verify(args.exe.resolve(), server, Path(folder).resolve())
        finally:
            server.shutdown()
    print("Large session survived restart, reused unchanged parts and rejected damaged data")
