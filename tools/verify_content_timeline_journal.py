#!/usr/bin/env python3
"""Replay interrupted and mismatched Time Machine appends in disposable profiles."""
import argparse
import hashlib
import json
from pathlib import Path
import time
from urllib.parse import urlsplit

from benchmark_content_startup_win import populated_workspace
from verify_content_workspace_session import launch, MARKER, require_rejection
from verify_content_bookmark_sync import parse_probe_args, running, temporary_workspace, wait


def digest(data):
    return hashlib.sha256(data).hexdigest().encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    app = parse_probe_args(parser, __file__).app.resolve(strict=True)
    now = int(time.time() * 1000)

    def line(t, label):
        return json.dumps(dict(t=t, w="work", p="work", a=0, tabs=[
            ["https://example.invalid/", label]])).encode() + b"\n"

    original = b"".join(line(now - 10000 + i, "original") for i in range(100))
    delta = line(now - 10, "new") + line(now - 5, "tail")
    record = (str(len(original)).encode() + b"\n" + digest(original[-4096:]) +
              digest(delta) + delta)
    for count in (0, len(delta) // 2, len(delta), -1):
        with temporary_workspace() as directory:
            root = Path(directory).resolve()
            path = root / "ContentWorkspaceSession.timeline.jsonl"
            journal = path.with_suffix(".jsonl.pending")
            journal.write_bytes(record)
            content = original + (delta[:count] if count >= 0 else b"wrong")
            path.write_bytes(content)
            with running(app, root):
                if count < 0:
                    time.sleep(3)
                    assert journal.read_bytes() == record and path.read_bytes() == content
                else:
                    assert wait(lambda: not journal.exists(), 15)
                    assert path.read_bytes().startswith(original + delta)
                    assert path.read_bytes().count(b'"tail"') == 1
    with populated_workspace(app) as root:
        path = root / "ContentWorkspaceSession.timeline.jsonl"
        path.write_bytes(original)
        before = path.stat().st_ino
        data = json.loads((root / "ContentWorkspaceSession.json").read_bytes())
        origin = "http://" + urlsplit(data["personal"]["tabs"][0]["url"]).netloc
        # A changed URL in a reused slot must undergo normal URL validation.
        invalid = original + delta.replace(b"https://example.invalid/", b"https://user@example.invalid/")
        path.write_bytes(invalid)
        require_rejection(launch(app, root, origin), "Invalid Content workspace timeline")
        assert path.read_bytes() == invalid
        path.write_bytes(original)
        result = launch(app, root, origin)
        assert result.returncode == 0 and MARKER in result.stdout, result.stderr
        saved = path.read_bytes()
        assert saved.startswith(original) and len(saved) > len(original), len(saved)
        assert path.stat().st_ino == before, "ordinary save replaced the base file"
        assert not path.with_suffix(".jsonl.pending").exists()
        for row in saved.splitlines():
            assert json.loads(row)["w"] in ("personal", "work")
    print("Timeline journal passed missing, torn, complete and mismatched append cases.")


if __name__ == "__main__":
    main()
