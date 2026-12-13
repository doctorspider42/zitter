#!/usr/bin/env python3
"""Exercise encrypted folder sync in disposable Windows workspaces."""
import argparse
import secrets
import tempfile
import time
import uuid
from pathlib import Path

from verify_content_bookmark_sync import (
    click_control, expect, parse_probe_args, pin, prepare, read_json, request,
    running, temporary_workspace, visible_window, wait, write_json,
)

SETTINGS = {"Zitter — Ustawienia", "Zitter — Settings", "Zitter — Preferences"}
PROMPT = {"Sync encryption", "Szyfrowanie synchronizacji"}


def configure(app, root, folder, key, shot, theme, opt_in=False):
    prepare(root, folder, "local")
    prefs = root / "BookmarkSync.json"
    prefs.unlink()
    with running(app, root, theme=theme) as channel:
        click_control(channel, {"Hasła i profile", "Passwords and profiles"}, SETTINGS)
        click_control(channel, {"Wybierz folder…", "Choose a folder…"}, SETTINGS)
        window = wait(lambda: visible_window(channel, PROMPT), 10)
        assert window, request(channel, {"cmd": "windows"})
        time.sleep(0.7)
        if shot:
            expect(request(channel, {"cmd": "shot", "window": window,
                                     "path": str(shot.resolve()), "scale": 1}), "shot")
        expect(request(channel, {"cmd": "key", "window": window,
                                 "key": "a", "modifiers": ["ctrl"]}), "select")
        expect(request(channel, {"cmd": "type", "window": window, "text": key}), "type")
        if opt_in:
            click_control(channel, {"Sync open tabs", "Synchronizuj otwarte karty"}, PROMPT)
            click_control(channel, {"Include URLs with query parameters or fragments (#)",
                                    "Uwzględnij adresy z parametrami lub fragmentem (#)"}, PROMPT)
        click_control(channel, {"Continue", "Kontynuuj"}, PROMPT)
        # Stop at the native picker. Supply only our disposable folder below.
        assert wait(lambda: prefs.exists() and read_json(prefs).get("wrapped_key"), 20)
    config = read_json(prefs)
    assert key not in prefs.read_text(encoding="utf-8")
    assert bool(config.get("sync_tabs")) == opt_in
    assert bool(config.get("url_parameters")) == opt_in
    config.update(method="folder-v3", device=str(uuid.uuid4()), folder=str(folder))
    write_json(prefs, config)
    return prefs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("--shot", type=Path)
    parser.add_argument("--theme", choices=("light", "dark"), default="light")
    args = parse_probe_args(parser, __file__)
    app = args.app.resolve(strict=True)
    with temporary_workspace() as a, temporary_workspace() as b, tempfile.TemporaryDirectory() as shared:
        first, second, folder = map(lambda p: Path(p).resolve(), (a, b, shared))
        key = secrets.token_hex(32)
        prefs = configure(app, first, folder, key, args.shot, args.theme)
        session = first / "ContentWorkspaceSession.json"
        data = read_json(session)
        data["work"]["pins"].extend([pin("query", url="https://example.org/?secret=secret"),
                                      pin("hash", url="https://example.org/#secret")])
        data["work"]["tabs"].append({"title": "", "url": "https://example.org/no-sync"})
        write_json(session, data)
        directory = folder / "Zitter Bookmarks" / "sync-v3"
        with running(app, first):
            assert wait(lambda: read_json(prefs).get("ledger"), 20)
            snapshot = read_json(prefs)["snapshot"]
            assert [item["id"] for item in snapshot["space/work"]] == ["local"]
            assert "tabs2/work" not in snapshot
        assert {"query", "hash"} <= {p["id"] for p in read_json(session)["work"]["pins"]}
        assert not (directory.parent / "sync-v2").exists()
        index = next(directory.glob("index-*.json"))
        for path in directory.iterdir():
            wire = path.read_bytes()
            assert b"example.org" not in wire and b"space/work" not in wire
        remote = configure(app, second, folder, key, None, args.theme)
        other = second / session.name
        data = read_json(other)
        data["work"]["pins"] = [pin("peer")]
        write_json(other, data)
        with running(app, second):
            assert wait(lambda: "local" in read_json(remote).get("ledger", {}).get("space/work", {}), 25)
        with temporary_workspace() as c:
            third = Path(c).resolve()
            other_key = configure(app, third, folder, secrets.token_hex(32), None,
                                  args.theme, opt_in=True)
            data = read_json(third / session.name)
            data["work"]["pins"].append(pin("query", url="https://example.org/?secret=secret"))
            data["work"]["tabs"].append({"title": "", "url": "https://example.org/opt-in"})
            write_json(third / session.name, data)
            before = {p: p.read_bytes() for p in directory.iterdir()}
            with running(app, third):
                time.sleep(4)
                assert not read_json(other_key).get("ledger")
            assert before == {p: p.read_bytes() for p in directory.iterdir()}
            config = read_json(other_key)
            target = third / "separate"
            target.mkdir()
            config["folder"] = str(target)
            write_json(other_key, config)
            with running(app, third):
                assert wait(lambda: read_json(other_key).get("ledger"), 20)
                snapshot = read_json(other_key)["snapshot"]
                assert "query" in {item["id"] for item in snapshot["space/work"]}
                assert any(t["url"].endswith("/opt-in") for t in snapshot["tabs2/work"])
            config = read_json(other_key)
            del config["wrapped_key"]
            write_json(other_key, config)
            with running(app, third):
                time.sleep(4)
                assert not (target / "Zitter Bookmarks" / "sync-v2").exists()
        original = index.read_bytes()
        index.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        before = {p: p.read_bytes() for p in directory.iterdir()}
        with running(app, first):
            time.sleep(4)
            assert "peer" not in read_json(prefs)["ledger"]["space/work"]
        assert before == {p: p.read_bytes() for p in directory.iterdir()}
        print("Encrypted exchange, privacy defaults, key reload and tamper rejection passed.")


if __name__ == "__main__":
    main()
