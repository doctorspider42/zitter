#!/usr/bin/env python3
"""Verify which connection Zitter opens while an address is being typed.

Runs the packaged app in a disposable workspace, off the desktop. A public
looking host name is mapped to loopback listeners, so nothing leaves the
machine:

- a bare address connects to the HTTPS port that the navigation will use, not
  to port 80;
- a prefix completed from history connects to the completed site.

Enter is never pressed for the checked addresses.
"""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import plistlib
import secrets
import socket
import subprocess
import sys
import threading
import time

from verify_content_automation import (
    PALETTE_TITLES, ROOT, expect, request, temporary_workspace, wait)
from windows_test_desktop import parse_probe_args

HOST = "zitter-preconnect-probe.com"


class Listener:
    """Counts TCP connections and closes them."""

    def __init__(self):
        self.count = 0
        self.socket = socket.create_server(("127.0.0.1", 0))
        self.port = self.socket.getsockname()[1]
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                connection, _ = self.socket.accept()
            except OSError:
                return
            self.count += 1
            connection.close()


class Site(ThreadingHTTPServer):
    """An HTTP/1.0 page, so that no connection is left to reuse."""
    daemon_threads = True

    def __init__(self):
        self.connections = 0
        self.pages = 0
        super().__init__(("localhost", 0), Page)

    def get_request(self):
        accepted = super().get_request()
        self.connections += 1
        return accepted


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.pages += self.path == "/"
        body = b"<!doctype html><title>Preconnect probe</title><link rel=icon href='data:,'>"
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def verify(sock_path, secure, plain, site):
    def palette():
        windows = expect(request(sock_path, {"cmd": "windows"}), "windows")["windows"]
        return next((w for w in windows if w["visible"] and w["title"] in PALETTE_TITLES), None)

    def key(name, window=None, modifiers=()):
        command = {"cmd": "key", "key": name, "modifiers": list(modifiers)}
        if window:
            command["window"] = window
        expect(request(sock_path, command), f"key {name}")

    def type_address(text):
        key("t", modifiers=("ctrl" if os.name == "nt" else "cmd",))
        opened = wait(palette, 10)
        if not opened:
            raise AssertionError("the palette did not open")
        expect(request(sock_path, {"cmd": "type", "text": text, "window": opened["id"]}), "type")
        return opened["id"]

    def close(window):
        key("escape", window)
        if not wait(lambda: not palette(), 10):
            raise AssertionError("Escape did not close the palette")

    window = type_address(HOST)
    reached = wait(lambda: secure.count, 5)
    time.sleep(0.5)
    if not reached or plain.count:
        raise AssertionError(f"typing {HOST}: {secure.count} connections to the HTTPS port, "
                             f"{plain.count} to port 80")
    close(window)

    window = type_address(f"localhost:{site.server_port}")
    key("return", window)
    if not wait(lambda: site.pages, 15):
        raise AssertionError("the history page did not load")
    time.sleep(2)  # The title and the visit reach the history database.
    before = site.connections
    window = type_address("localh")
    if not wait(lambda: site.connections > before, 5):
        raise AssertionError("a completed address opened no connection")
    if site.pages != 1:
        raise AssertionError("typing alone loaded the page")
    close(window)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path, nargs="?", default=ROOT / "build/ZitterContentLab.app")
    args = parse_probe_args(parser, __file__)
    executable = args.app.resolve(strict=True)
    if os.name != "nt":
        with (executable / "Contents/Info.plist").open("rb") as stream:
            executable = executable / "Contents/MacOS" / plistlib.load(stream)["CFBundleExecutable"]

    secure, plain, site = Listener(), Listener(), Site()
    threading.Thread(target=site.serve_forever, daemon=True).start()
    with temporary_workspace() as temporary:
        root = Path(temporary).resolve()
        root.chmod(0o700)
        if os.name != "nt":
            cookie_key = root / "probe-cookie-key"
            cookie_key.write_bytes(secrets.token_bytes(32))
            cookie_key.chmod(0o600)
        sock_path = root / "automation.sock"
        automation = "--zitter-automation" + ("=hidden" if sys.platform == "darwin" else "")
        with (root / "app.log").open("w") as log:
            process = subprocess.Popen(
                [str(executable), "--zitter-content-workspace",
                 f"--zitter-content-workspace-root={root}", automation,
                 f"--host-resolver-rules=MAP {HOST}:443 127.0.0.1:{secure.port},"
                 f"MAP {HOST}:80 127.0.0.1:{plain.port}"],
                stdout=log, stderr=log, start_new_session=True)
            try:
                if not wait(lambda: request(sock_path, {"cmd": "ping"}, 3).get("ok"), 40):
                    raise AssertionError("the automation socket did not answer")
                time.sleep(2)  # First paint.
                verify(sock_path, secure, plain, site)
            except AssertionError as error:
                print(f"Preconnect check failed: {error}", file=sys.stderr)
                print((root / "app.log").read_text(errors="replace")[-1500:], file=sys.stderr)
                raise SystemExit(1)
            finally:
                if process.poll() is None:
                    if os.name == "nt":
                        subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                                       capture_output=True, timeout=10)
                    else:
                        process.terminate()
                try:
                    process.wait(20)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(5)
    print("Zitter Content address preconnect passed")


if __name__ == "__main__":
    main()
