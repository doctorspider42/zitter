"""Verify the first restored document uses the cached list on Windows."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import subprocess
import sys
import threading

from verify_content_automation import temporary_workspace
from verify_content_workspace_session import (SESSION_FILE, WINDOWS_LOCAL_STATE,
                                              new_wrapped_windows_key, seed_session)
from windows_test_desktop import parse_probe_args


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.paths.append(self.path)
        if self.path.endswith("/active"):
            body = (b'<script src="/startup-blocked.js"></script>'
                    b'<script src="/startup-allowed.js"></script>')
            mime = "text/html"
        else:
            body = b'fetch("/finished")' if self.path == "/startup-allowed.js" else b""
            mime = "text/javascript"
        self.send_response(200)
        self.send_header("Content-Type", mime)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        if self.path == "/finished":
            self.server.finished.set()


def verify(exe, server, active, block):
    server.paths = []
    server.finished = threading.Event()
    with temporary_workspace() as folder:
        root = Path(folder).resolve()
        (root / WINDOWS_LOCAL_STATE).write_text(json.dumps({
            "os_crypt": {"encrypted_key": new_wrapped_windows_key()}}), encoding="utf-8")
        session = seed_session(f"http://127.0.0.1:{server.server_port}")
        session["active_workspace"] = active
        (root / SESSION_FILE).write_text(json.dumps(session), encoding="utf-8")
        cache = root / "Zitter Filter Lists"
        cache.mkdir()
        with (cache / "easylist.txt").open("w", encoding="utf-8") as file:
            file.write("[Adblock Plus 2.0]\n")
            for i in range(25000):
                file.write(f"||padding-{i}.invalid^\n")
            if block:
                file.write("/startup-blocked.js$script\n")
        process = subprocess.Popen(
            [exe, "--zitter-content-workspace", f"--zitter-content-workspace-root={root}",
             "--zitter-automation", "--no-proxy-server"], creationflags=subprocess.CREATE_NO_WINDOW,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            if not server.finished.wait(30) or f"/{active}/active" not in server.paths:
                raise AssertionError(f"Restored page did not finish: {server.paths}")
            if ("/startup-blocked.js" in server.paths) == block:
                raise AssertionError(f"Wrong first-page filtering: {server.paths}")
        finally:
            if process.poll() is None:
                subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                               capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            process.wait(15)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    args = parse_probe_args(parser, __file__)
    if sys.platform != "win32":
        parser.error("requires Windows")
    with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for active, block in (("work", False), ("personal", True), ("work", True)):
                verify(args.exe.resolve(), server, active, block)
        finally:
            server.shutdown()
    print("First restored request passed with both profiles and the unfiltered control")
