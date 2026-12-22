#!/usr/bin/env python3
"""Verify the file previews of the packaged macOS app.

Opens a file of every kind over HTTP and some from the disk in a disposable
workspace. A preview has no network and no way to report back, so the check looks
at what leaves it: the tab's title, the files its buttons save, and its zoom
buttons, which a file that could not be shown does not have. Attachments and
archives from the web must still download. The windows stay off the desktop.
"""

import argparse
import gzip
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import plistlib
import secrets
import subprocess
import sys
import tempfile
import threading

from preview_fixtures import FILES
from verify_content_automation import (
    PALETTE_TITLES, ROOT, SIDEBAR_TITLES, expect, request, wait)

HOSTILE = b"""# Hostile
<script>document.title = "script ran"</script>
<img src="x" onerror="document.title = 'handler ran'">
![beacon](/beacon.png)
<iframe src="/beacon.html"></iframe>
"""
FONTS = b"""<!doctype html><title>?</title>
<span style="font: 20px monospace">iiii</span><br><span style="font: 20px monospace">WWWW</span>
<script>const [a, b] = [...document.querySelectorAll("span")].map(item => item.offsetWidth);
document.title = a === b ? "Fixed width" : "Not fixed width";</script>"""
PAGES = {
    "hostile.md": ("text/markdown", HOSTILE),
    "broken.xlsx": (FILES["report.xlsx"][0], b"PK\x03\x04 not a workbook"),
    "fonts": ("text/html", FONTS),
    "other": ("text/html", b"<title>Other</title>"),
}
SHOWN = [name for name in FILES if name not in ("files.zip", "song.mp3")]
requests = []


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        requests.append(self.path)
        folder, _, name = self.path.rpartition("/")
        if name not in FILES and name not in PAGES:
            self.send_error(404)
            return
        mime, body = FILES.get(name) or PAGES[name]
        self.send_response(200)
        self.send_header("Content-Type", mime)
        if folder == "/attachment":
            self.send_header("Content-Disposition", f'attachment; filename="attached-{name}"')
        if folder == "/gzip":
            body = gzip.compress(body)
            self.send_header("Content-Encoding", "gzip")
        if folder == "/strict":
            self.send_header("Content-Security-Policy", "default-src 'none'; sandbox")
            self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def verify(sock_path, root, origin):
    def command(**values):
        return expect(request(sock_path, values), values["cmd"])

    def window(titles):
        return next((item for item in command(cmd="windows")["windows"]
                     if item["visible"] and item["title"] in titles), None)

    def names(target):
        return [view.get("name") for view in command(cmd="tree", window=target)["views"]]

    main = wait(lambda: (item := window({"Zitter"})) and item["width"] > 600 and item, 30)
    sidebar = wait(lambda: window(SIDEBAR_TITLES), 15)
    if not main or not sidebar:
        raise AssertionError("the app did not show its windows")

    def click(x, y):
        command(cmd="click", window=main["id"], x=x, y=y, button="left", count=1)

    def titled(title):
        if not wait(lambda: title in names(sidebar["id"]), 15):
            raise AssertionError(f"no tab {title!r}: {names(sidebar['id'])}")

    def open_page(address, title):
        command(cmd="key", key="l", modifiers=["cmd"])
        palette = wait(lambda: window(PALETTE_TITLES), 10)
        if not palette:
            raise AssertionError("the address bar did not open")
        command(cmd="type", text=address, window=palette["id"])
        entry = wait(lambda: next((name for name in names(palette["id"])
                                   if name in ("Otwórz", "Open")), None), 5)
        if not entry:
            raise AssertionError(f"no suggestion to open {address}")
        command(cmd="click", window=palette["id"], name=entry, button="left", count=1)
        if title:
            titled(title)

    def picture(crop):
        path = root / "crop.png"
        command(cmd="shot", path=str(path), window=main["id"], scale=1, crop=crop)
        return path.read_bytes()

    center = main["width"] // 2 + 128
    zoom = {"x": center - 60, "y": 48, "width": 120, "height": 24}
    body = {"x": 300, "y": 90, "width": 300, "height": 300}

    def saved(name, expected):
        path = root / "Downloads" / name
        if not wait(lambda: path.is_file() and path.read_bytes() == expected, 10):
            raise AssertionError(f"{name} was not saved as it was")

    open_page(f"{origin}/broken.xlsx", "broken.xlsx")
    wait(lambda: False, 1)
    failed = picture(zoom)

    def shown(name):
        if not wait(lambda: picture(zoom) != failed, 10):
            raise AssertionError(f"{name} was not shown")

    open_page(f"{origin}/fonts", "Fixed width")
    for number, name in enumerate(SHOWN):
        # The site's own policy must not reach the preview, nor its encoding.
        open_page(f"{origin}/{('strict', 'gzip')[number % 2]}/{name}", name)
        shown(name)
        click(main["width"] - 31, 60)  # Save, the last toolbar button
        saved(name, FILES[name][1])

    # Zoom commands scale the document and leave the toolbar where it is.
    before = picture(body)
    command(cmd="key", key="minus", modifiers=["cmd"], window=main["id"])
    if not wait(lambda: picture(body) != before, 5):
        raise AssertionError("the zoom command did not change the document")
    command(cmd="key", key="r", modifiers=["cmd"], window=main["id"])
    wait(lambda: False, 1)
    shown("a reloaded preview")

    open_page(f"{origin}/song.mp3", "Zitter probe")  # The title in its tags.
    open_page(f"{origin}/hostile.md", "hostile.md")
    shown("hostile.md")
    wait(lambda: False, 1)
    titled("hostile.md")
    if any("beacon" in path or path.endswith("/x") for path in requests):
        raise AssertionError(f"a document reached the network: {requests}")

    for name in ("report.xlsx", "song.mp3", "files.zip"):
        (root / name).write_bytes(FILES[name][1])
    open_page(str(root / "report.xlsx"), "report.xlsx")
    shown("a workbook from the disk")
    open_page(str(root / "song.mp3"), "Zitter probe")
    open_page(str(root / "files.zip"), "files.zip")
    shown("an archive from the disk")
    click(center, 182)  # tool.bin, the last row, has no view and is saved
    if not wait((root / "Downloads/tool.bin").is_file, 10):
        raise AssertionError("a file of the archive was not saved")

    open_page(f"{origin}/other", "Other")
    open_page(f"{origin}/files.zip", None)
    saved("files.zip", FILES["files.zip"][1])
    open_page(f"{origin}/attachment/data.json", None)
    saved("attached-data.json", FILES["data.json"][1])
    titled("Other")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path, nargs="?", default=ROOT / "build/ZitterContentLab.app")
    app = parser.parse_args().app.resolve(strict=True)
    with (app / "Contents/Info.plist").open("rb") as stream:
        executable = app / "Contents/MacOS" / plistlib.load(stream)["CFBundleExecutable"]
    server = ThreadingHTTPServer(("127.0.0.1", 0), Fixture)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with tempfile.TemporaryDirectory(prefix="zitter-content-probe-") as temporary:
        root = Path(temporary).resolve()
        os.chmod(root, 0o700)
        key = root / "probe-cookie-key"
        key.write_bytes(secrets.token_bytes(32))
        key.chmod(0o600)
        sock_path = root / "automation.sock"
        with open(root / "app.log", "w") as log:
            process = subprocess.Popen(
                [str(executable), "--zitter-content-workspace",
                 f"--zitter-content-workspace-root={root}", "--zitter-automation=hidden"],
                stdout=log, stderr=log, start_new_session=True)
            try:
                if not wait(lambda: request(sock_path, {"cmd": "ping"}, 3).get("ok"), 40):
                    raise AssertionError("the automation socket did not answer")
                verify(sock_path, root, f"http://127.0.0.1:{server.server_port}")
            except AssertionError as error:
                print(f"File preview check failed: {error}", file=sys.stderr)
                print((root / "app.log").read_text(errors="replace")[-1500:], file=sys.stderr)
                raise SystemExit(1)
            finally:
                process.terminate()
                try:
                    process.wait(20)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(5)
                server.shutdown()
    print("Zitter Content file previews passed")


if __name__ == "__main__":
    main()
