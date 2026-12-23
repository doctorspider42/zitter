#!/usr/bin/env python3
"""Verify several regular windows over the same tabs in the packaged app.

Drives the app through <root>/automation.sock in a disposable workspace root:
windows share their tab list, a tab shown in two of them has a live page in
each, one shown in a single window moves without reloading, closing a window keeps the others and every tab, and a restart brings the
windows back. Test windows stay off the desktop.
"""

import argparse
import ctypes
import http.server
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / ".claude/skills/verify-ui/scripts"))
sys.path.insert(0, str(ROOT / "tools"))
from ui_ipc import request
from verify_content_automation import (
    AUTOMATION, MODIFIER, PALETTE_TITLES, SIDEBAR_TITLES, expect, prepare_workspace,
    probe_executable, stop_probe, temporary_workspace, wait)
from windows_test_desktop import parse_probe_args

PRIVATE_TITLES = {"Zitter — tryb prywatny", "Zitter — Private browsing"}
MOVE_TO_WINDOW = {"Przenieś do nowego okna", "Move to new window"}
CLOSE_TAB = {"Zamknij kartę", "Close tab"}
DELETE_SPACE = {"Usuń przestrzeń", "Remove space", "Delete space"}
SPLIT = {"Otwórz obok w Split View", "Open alongside in Split View"}
# The title follows the field, so the sidebar tells whether a page is the same
# live document: a reload would empty it.
PAGE = """<!doctype html><meta charset=utf-8><title>{name}:</title>
<body style="margin:0"><textarea id=t autofocus style="width:100vw;height:90vh"></textarea>
<script>t.oninput=()=>document.title='{name}:'+t.value</script>"""


class Server(http.server.ThreadingHTTPServer):
    def __init__(self):
        self.loads = {}
        super().__init__(("127.0.0.1", 0), Handler)


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        name = self.path.strip("/")
        if name == "favicon.ico":
            self.send_error(404)
            return
        self.server.loads[name] = self.server.loads.get(name, 0) + 1
        body = PAGE.format(name=name).encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        # So that every document the app opens is counted here.
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


class App:
    def __init__(self, executable, root, origin, theme):
        self.root, self.origin = root, origin
        self.order = []
        self.sock = root / "automation.sock"
        self.sock.unlink(missing_ok=True)
        self.log = open(root / "app.log", "a")
        self.process = subprocess.Popen(
            [str(executable), "--zitter-content-workspace",
             f"--zitter-content-workspace-root={root}", AUTOMATION,
             f"--zitter-content-workspace-theme={theme}"],
            stdout=self.log, stderr=self.log, start_new_session=True)
        self.until(lambda: request(self.sock, {"cmd": "ping"}, 3).get("ok"),
                   "the automation socket did not answer", 40)

    def send(self, cmd, **args):
        return expect(request(self.sock, {"cmd": cmd, **args}, 20), f"{cmd} {args}")

    def until(self, predicate, what, timeout=10):
        def ready():
            if self.process.poll() is not None:
                raise AssertionError(f"{what}: the app exited with {self.process.returncode}")
            return predicate()
        if not (value := wait(ready, timeout)):
            raise AssertionError(what)
        return value

    def titled(self, titles):
        return [w["id"] for w in self.send("windows")["windows"]
                if w["visible"] and w["title"] in titles]

    def windows(self):
        """Regular windows as (window, its sidebar), oldest first."""
        listed = self.send("windows")["windows"]
        mains = [w["id"] for w in listed if w["title"] == "Zitter" and w["visible"]]
        if os.name == "nt":
            # Handles do not grow, but a sidebar is owned by its window.
            owned = {ctypes.windll.user32.GetAncestor(ctypes.c_void_p(w["id"]), 3) & 0xffffffff:
                     w["id"] for w in listed if w["title"] in SIDEBAR_TITLES and w["visible"]}
            self.order += [i for i in mains if i in owned and i not in self.order]
            return [(i, owned[i]) for i in self.order if i in mains and i in owned]
        sidebars = sorted(w["id"] for w in listed if w["title"] in SIDEBAR_TITLES and w["visible"])
        # A window creates its sidebar right after itself; ids grow.
        private = self.titled(PRIVATE_TITLES)
        pairs = [(max((i for i in mains + private if i < sidebar), default=None), sidebar)
                 for sidebar in sidebars]
        return [pair for pair in pairs if pair[0] in mains]

    def count(self, wanted):
        return self.until(lambda: (w := self.windows()) and len(w) == wanted and w,
                          f"expected {wanted} regular windows, have {self.windows()}")

    def names(self, window):
        return [view["name"] for view in self.send("tree", window=window)["views"]]

    def types(self, window, bar, page, text, what):
        """Types into the window's page and waits for its own title."""
        self.write(window, text)
        return self.until(lambda: next((t for t in self.tabs(bar)
                                        if t.startswith(page + ":") and text in t), None), what)

    def tabs(self, sidebar):
        return [name for name in dict.fromkeys(self.names(sidebar))
                if name[:2] in ("a:", "b:", "c:")]

    def click(self, window, names):
        name = next((n for n in self.names(window) if n in names), None)
        if not name:
            raise AssertionError(f"none of {names} in {self.names(window)}")
        self.send("click", window=window, name=name)

    def menu(self, sidebar, tab, names):
        self.send("click", window=sidebar, name=tab, button="right")
        menu = self.until(lambda: self.titled({""}), f"no context menu for {tab}")[0]
        self.click(menu, names)

    def palette(self):
        return self.until(lambda: self.titled(PALETTE_TITLES), "no command palette")[0]

    def open(self, window, page):
        self.send("key", window=window, key="t", modifiers=[MODIFIER])
        palette = self.palette()
        self.send("type", window=palette, text=f"{self.origin}/{page}")
        time.sleep(0.4)
        self.send("key", window=palette, key="return")
        self.until(lambda: any(f"{page}:" in self.tabs(s) for _, s in self.windows()),
                   f"{page} did not open")
        time.sleep(0.3)

    def write(self, window, text):
        self.send("click", window=window, x=500, y=300)
        self.send("type", window=window, text=text)

    def new_window(self, window):
        before = {main for main, _ in self.windows()}
        self.send("key", window=window, key="n", modifiers=[MODIFIER])
        self.count(len(before) + 1)
        self.send("key", window=self.palette(), key="escape")
        return next(pair for pair in self.windows() if pair[0] not in before)

    def session(self, predicate, what):
        path = self.root / "ContentWorkspaceSession.json"
        return self.until(lambda: path.exists() and (s := json.loads(path.read_text()))
                          and predicate(s) and s, what)

    def quit(self):
        if os.name == "nt":
            self.click(self.windows()[0][0], {"Zitter menu", "Menu Zitter"})
            menu = self.until(lambda: self.titled({""}), "no Zitter menu")[0]
            self.click(menu, {"Zamknij Zitter", "Exit Zitter"})
            check(self.process.wait(20) == 0, "the app did not quit cleanly")
            return
        # As Cmd+Q: the menu bar is out of the automation channel's reach.
        subprocess.run(["osascript", "-l", "JavaScript", "-e",
                        "ObjC.import('AppKit'); $.NSRunningApplication"
                        f".runningApplicationWithProcessIdentifier({self.process.pid}).terminate"],
                       check=True, capture_output=True, timeout=10)
        check(self.process.wait(20) == 0, "the app did not quit cleanly")

    def stop(self):
        stop_probe(self.process)
        self.log.close()


def check(value, what):
    if not value:
        raise AssertionError(what)


def verify(executable, root, server, theme):
    origin = f"http://127.0.0.1:{server.server_port}"
    app = App(executable, root, origin, theme)
    try:
        first, first_bar = app.until(app.windows, "no window", 30)[0]
        time.sleep(1)
        for page in "abc":
            app.open(first, page)
        app.write(first, "x")
        app.until(lambda: "c:x" in app.tabs(first_bar), "the page took no text")

        # A second window on the same tab has a live page of its own.
        second, second_bar = app.new_window(first)
        app.until(lambda: server.loads["c"] == 2, "the second window opened no page of its own")
        check([name[:2] for name in app.tabs(second_bar)] == ["a:", "b:", "c:"],
              "the windows list different tabs")
        time.sleep(0.5)
        app.types(second, second_bar, "c", "y", "the second window's page takes no text")
        check("c:x" in app.tabs(first_bar), "typing in one window changed the other's page")
        app.types(first, first_bar, "c", "z", "the first window's page takes no text")
        mine = next(t for t in app.tabs(second_bar) if t.startswith("c:"))
        check("z" not in mine, "the windows share one page")

        # A page only one window shows moves with its document, and each window
        # keeps its own page of the tab it left.
        app.send("click", window=second_bar, name="a:")
        time.sleep(0.4)
        app.types(second, second_bar, "a", "s", "the second window cannot show another tab")
        app.until(lambda: "a:s" in app.tabs(first_bar), "a tab title did not reach the other window")
        app.send("click", window=second_bar, name=mine)
        time.sleep(0.4)
        app.types(second, second_bar, "c", "w", "the second window lost its page")
        check(server.loads == {"a": 1, "b": 1, "c": 2}, f"a page reloaded: {server.loads}")
        check("w" not in app.tabs(first_bar)[2], "the windows share one page after a switch")

        # A split is on screen in both windows, each with pages of its own.
        app.send("click", window=second_bar, name="a:s")
        app.menu(second_bar, "b:", SPLIT)
        time.sleep(0.6)
        app.send("click", window=first_bar, name="a:s")
        app.until(lambda: server.loads["a"] == 2 and server.loads["b"] == 2,
                  f"the split has no pages in the first window: {server.loads}")
        page = app.tabs(first_bar)[2]
        app.send("click", window=first_bar, name=page)
        time.sleep(0.4)

        # Moving a tab from its menu takes the live page along; then it closes
        # from a window that does not show it.
        loads = dict(server.loads)
        app.menu(first_bar, page, MOVE_TO_WINDOW)
        third, third_bar = app.count(3)[-1]
        time.sleep(0.4)
        moved = app.types(third, third_bar, "c", "q", "the moved tab is not in its new window")
        check("z" in moved and "x" in moved, f"the moved page lost its document: {moved}")
        check(server.loads == loads, f"moving a tab reloaded a page: {server.loads}")
        app.menu(first_bar, next(t for t in app.tabs(first_bar) if t.startswith("c:")), CLOSE_TAB)
        app.until(lambda: not any(t.startswith("c:") for bar in (first_bar, second_bar, third_bar)
                                  for t in app.tabs(bar)),
                  "the closed tab stayed in another window")
        app.open(first, "c")

        # Closing windows, the first one included, keeps tabs and the app.
        def pages(bar):
            return [name[:2] for name in app.tabs(bar)]
        tabs = pages(first_bar)
        app.send("close", window=third)
        app.count(2)
        check(pages(first_bar) == tabs, "closing a window closed tabs")
        app.send("close", window=first)
        (second, second_bar), = app.count(1)
        check(pages(second_bar) == tabs, "closing the first window closed tabs")
        app.send("click", window=second_bar, name="c:")
        time.sleep(0.4)
        app.types(second, second_bar, "c", "k", "the last window cannot show a tab")
        app.session(lambda s: "windows" not in s, "a closed window stayed in the session")
        again, again_bar = app.new_window(second)
        app.send("click", window=again_bar,
                 name=next(t for t in app.tabs(again_bar) if t.startswith("a:")))
        time.sleep(0.4)
        app.types(again, again_bar, "a", "m", "a reopened window shows no page")

        # A tab dropped outside the window opens in a new one.
        name = next(t for t in app.tabs(again_bar) if t.startswith("b:"))
        row = next(v for v in app.send("tree", window=again_bar)["views"] if v["name"] == name)
        x, y = row["x"] + 20, row["y"] + row["height"] / 2
        app.send("drag", window=again_bar, x=x, y=y, to_x=x + 700, to_y=y + 700, steps=20)
        dropped, dropped_bar = app.count(3)[-1]
        time.sleep(0.4)
        loads = dict(server.loads)

        # Deleting a space moves the window that shows it to another one.
        personal = next(n for n in app.names(again_bar)
                        if n in ("Przestrzeń: Personal", "Space: Personal"))
        app.click(dropped_bar, {personal})
        app.until(lambda: not app.tabs(dropped_bar), "one window did not switch its space")
        check(pages(again_bar) == tabs, "switching a space changed another window")
        app.menu(again_bar, personal, DELETE_SPACE)
        dialog = app.until(lambda: [w["id"] for w in app.send("windows")["windows"]
                                    if w["visible"] and "Personal" in w["title"]],
                           "no question before deleting a space")[0]
        time.sleep(1)  # A dialog ignores clicks right after it opens.
        app.click(dialog, DELETE_SPACE)
        app.until(lambda: pages(dropped_bar) == tabs, "a window stayed in a deleted space")
        app.send("close", window=dropped)
        app.count(2)

        # Private windows stay apart.
        app.send("key", window=again, key="n", modifiers=[MODIFIER, "shift"])
        private = app.until(lambda: app.titled(PRIVATE_TITLES), "no private window")[0]
        app.send("close", window=private)
        app.until(lambda: not app.titled(PRIVATE_TITLES), "the private window did not close")
        app.count(2)
        check(server.loads == loads, f"a page reloaded: {server.loads}")
        app.quit()
        saved = json.loads((root / "ContentWorkspaceSession.json").read_text())
        windows = saved.get("windows", [])
        check(len(windows) == 1, f"quitting did not save both windows: {windows}")
        check(saved["work"]["active"] != windows[0]["selected"]["work"],
              "quitting saved one selection for both windows")
    finally:
        app.stop()

    # A restart brings both windows back with their own selected tabs.
    app = App(executable, root, origin, theme)
    try:
        pairs = app.until(lambda: len(w := app.windows()) == 2 and w, "windows did not come back", 30)
        app.until(lambda: len(server.loads) >= 2 and all(app.tabs(bar) for _, bar in pairs),
                  "restored windows do not show their tabs")
        lists = [[name[:2] for name in app.tabs(bar)] for _, bar in pairs]
        check(lists[0] == lists[1] and len(lists[0]) == 3, f"restored lists differ: {lists}")
        # The last window closes the app, and it comes back next time.
        app.send("close", window=pairs[0][0])
        app.count(1)
        app.send("close", window=app.windows()[0][0])
        check(app.process.wait(20) == 0, "closing the last window did not quit cleanly")
    finally:
        app.stop()

    # Files from before windows were saved, and entries that no longer match.
    path = root / "ContentWorkspaceSession.json"
    session = json.loads(path.read_text())
    session.pop("windows", None)
    for windows, wanted in ((None, 1), ([{"active_workspace": "space-gone",
                                         "selected": {"work": 99, "gone": 3}}], 2)):
        path.write_text(json.dumps(session | ({"windows": windows} if windows else {})))
        app = App(executable, root, origin, theme)
        try:
            app.until(lambda: len(app.windows()) == wanted, f"expected {wanted} windows from {windows}", 20)
            app.count(wanted)
        finally:
            app.stop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path, nargs="?", default=ROOT / "build/ZitterContentLab.app")
    parser.add_argument("--theme", choices=("light", "dark"), default="light")
    args = parse_probe_args(parser, __file__)
    executable = probe_executable(args.app)
    server = Server()
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with temporary_workspace() as temporary:
        root = Path(temporary).resolve()
        prepare_workspace(root)
        try:
            verify(executable, root, server, args.theme)
        except AssertionError as error:
            print(f"Windows check failed: {error}", file=sys.stderr)
            lines = (root / "app.log").read_text(errors="replace").splitlines()
            print("\n".join([line for line in lines if "CVDisplayLink" not in line][-25:]),
                  file=sys.stderr)
            raise SystemExit(1)
        finally:
            server.shutdown()
    print("Zitter Content windows passed")


if __name__ == "__main__":
    main()
