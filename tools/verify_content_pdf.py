#!/usr/bin/env python3
"""Verify the PDF viewer of the packaged macOS app.

Opens a small PDF form over HTTP and from the disk in a disposable workspace,
fills it in and saves it. The tab title comes from the PDF's metadata, so it
also shows that the engine, the viewer and the page around them can talk.
A PDF sent as an attachment must still download. The windows stay off the
desktop and files are saved in the workspace's own Downloads folder.
"""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import plistlib
import secrets
import subprocess
import sys
import tempfile
import threading

from verify_content_automation import (
    PALETTE_TITLES, ROOT, SIDEBAR_TITLES, expect, request, wait)

TITLE = "Zitter PDF probe"


def form_pdf():
    objects = [
        b"<</Type/Catalog/Pages 2 0 R/AcroForm<</Fields[5 0 R]"
        b"/DR<</Font<</F1 4 0 R>>>>/DA(/F1 14 Tf 0 g)>>>>",
        b"<</Type/Pages/Count 1/Kids[3 0 R]>>",
        b"<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Annots[5 0 R]>>",
        b"<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>",
        # The field covers the page, so a click anywhere on it lands inside.
        b"<</Type/Annot/Subtype/Widget/FT/Tx/T(name)/V()/Rect[0 0 595 842]/F 4"
        b"/P 3 0 R/DA(/F1 14 Tf 0 g)>>",
        b"<</Title(" + TITLE.encode() + b")>>",
    ]
    body, offsets = b"%PDF-1.6\n", []
    for number, item in enumerate(objects, 1):
        offsets.append(len(body))
        body += b"%d 0 obj\n%s\nendobj\n" % (number, item)
    table = b"".join(b"%010d 00000 n \n" % offset for offset in offsets)
    return body + (b"xref\n0 7\n0000000000 65535 f \n%strailer<</Size 7/Root 1 0 R"
                   b"/Info 6 0 R>>\nstartxref\n%d\n%%%%EOF\n" % (table, len(body)))


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        body = form_pdf() if self.path.endswith(".pdf") else b"<title>Other</title>"
        self.send_response(200)
        self.send_header("Content-Type",
                         "application/pdf" if self.path.endswith(".pdf") else "text/html")
        self.send_header("Content-Length", str(len(body)))
        if self.path == "/attachment.pdf":
            self.send_header("Content-Disposition", "attachment")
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
        if title and not wait(lambda: title in names(sidebar["id"]), 15):
            raise AssertionError(f"{address} did not show {title!r}: {names(sidebar['id'])}")

    def saved(name):
        path = root / "Downloads" / name
        if not wait(path.is_file, 10):
            raise AssertionError(f"{name} was not saved")
        return path.read_bytes()

    def fill_and_save(text, name):
        page = (main["width"] // 2 + 128, main["height"] // 2)
        for _ in range(3):  # The title can arrive before the first paint.
            click(*page)
            command(cmd="type", text=text, window=main["id"])
            wait(lambda: False, 0.5)
            click(main["width"] - 31, 60)  # Save, the last toolbar button
            if wait((root / "Downloads" / name).is_file, 3):
                break
        if text.encode() not in saved(name):
            raise AssertionError(f"{name} was saved without the filled-in field")

    open_page(f"{origin}/web.pdf", TITLE)
    fill_and_save("from the web", "web.pdf")
    # Zoom commands scale the document and leave the toolbar alone.
    toolbar = {"x": 166, "y": 48, "width": 24, "height": 20}
    body = {"x": 300, "y": 90, "width": 300, "height": 300}

    def picture(crop):
        path = root / "crop.png"
        command(cmd="shot", path=str(path), window=main["id"], scale=1, crop=crop)
        return path.read_bytes()

    before = picture(toolbar), picture(body)
    command(cmd="key", key="minus", modifiers=["cmd"], window=main["id"])
    if not wait(lambda: picture(body) != before[1], 5):
        raise AssertionError("the zoom command did not change the document")
    if picture(toolbar) != before[0]:
        raise AssertionError("the zoom command changed the toolbar")
    command(cmd="key", key="0", modifiers=["cmd"], window=main["id"])
    # The app drops the character of a zoom shortcut until the next key press,
    # and "type" sends characters alone.
    command(cmd="key", key="home", window=main["id"])
    open_page(f"{origin}/other", "Other")
    local = root / "local.pdf"
    local.write_bytes(form_pdf())
    open_page(str(local), TITLE)
    fill_and_save("from the disk", "local.pdf")
    open_page(f"{origin}/attachment.pdf", None)
    if saved("attachment.pdf") != form_pdf():
        raise AssertionError("the attachment differs from the original")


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
                print(f"PDF viewer check failed: {error}", file=sys.stderr)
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
    print("Zitter Content PDF viewer passed")


if __name__ == "__main__":
    main()
