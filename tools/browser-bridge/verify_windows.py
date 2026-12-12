"""Exercise the installed bridge with the bundled component in a disposable Windows workspace."""
import argparse
import asyncio
import base64
import json
from multiprocessing.connection import Client
import os
import subprocess
import sys
import tempfile
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

from bridge import endpoint
from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / ".claude/skills/verify-ui/scripts"))
from ui_ipc import request
from windows_test_desktop import parse_probe_args
from verify_content_workspace_session import new_wrapped_windows_key, seed_session


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.end_headers()
        self.wfile.write(b'<title>Bridge fixture</title><input aria-label="Message">'
                         b'<button onclick="this.textContent=document.querySelector(\'input\').value">Apply</button>')


async def check_mcp(origin):
    installed = Path(os.environ["ZITTER_BROWSER_BRIDGE_DIR"]) / "venv/Scripts/zitter-browser-mcp.exe"
    executable = installed if installed.exists() else Path(sys.executable).with_name("zitter-browser-mcp.exe")
    options = StdioServerParameters(command=str(executable), env=dict(os.environ))
    async with stdio_client(options) as (reader, writer), ClientSession(reader, writer) as session:
        await session.initialize()
        names = {tool.name for tool in (await session.list_tools()).tools}
        assert {"read_page", "click", "fill", "screenshot"} <= names

        async def call(name, **args):
            result = await session.call_tool(name, args)
            assert not result.isError, result.content
            return result

        for _ in range(50):
            result = await session.call_tool("list_tabs", {})
            if not result.isError:
                break
            await asyncio.sleep(.2)
        assert not result.isError, result.content
        tabs = result.structuredContent["result"]
        active = next(t["id"] for t in tabs if t["active"])
        snapshot = (await call("read_page", tab=active)).structuredContent
        def find(tag):
            return next(e["id"] for e in snapshot["elements"] if e["tag"] == tag)
        await call("fill", tab=active, element=find("INPUT"), text="Bridge works")
        await call("click", tab=active, element=find("BUTTON"))
        assert "Bridge works" in (await call("read_page", tab=active)).structuredContent["text"]
        shot = (await call("screenshot")).content[0]
        assert base64.b64decode(shot.data).startswith(b"\xff\xd8")
        tab = (await call("open_tab", url=origin)).structuredContent["id"]
        await call("navigate", tab=tab, url=origin + "/next")
        await call("activate_tab", tab=tab)
        await call("scroll", tab=tab, dy=200)
        # Zitter grants screen capture to the tab where the user clicked the action.
        denied = await session.call_tool("screenshot", {})
        assert denied.isError and "extension icon" in denied.content[0].text
        await call("close_tab", tab=tab)


def verify(root, origin, theme, screenshot, install_clients):
    # Isolate test clients and the native host from any connected user profile.
    state = root / "bridge"
    state.mkdir()
    (state / "bridge.key").write_bytes(os.urandom(32))
    os.environ["ZITTER_BROWSER_BRIDGE_DIR"] = str(state)
    if install_clients:
        for key in ("CODEX_HOME", "CLAUDE_CONFIG_DIR"):
            directory = root / key
            directory.mkdir()
            os.environ[key] = str(directory)
    (root / "ContentWorkspaceSession.json").write_text(json.dumps(seed_session(origin)))
    (root / "ContentWorkspaceLocalState.json").write_text(json.dumps({
        "os_crypt": {"encrypted_key": new_wrapped_windows_key()}}))
    app = ROOT / ".chromium/src/out/ZitterWinContent/zitter.exe"
    process = subprocess.Popen([app, "--zitter-content-workspace", "--zitter-automation",
                                "--zitter-content-restore-extensions",
                                f"--zitter-content-workspace-theme={theme}",
                                f"--zitter-content-workspace-root={root}"])
    def ui(cmd, **args):
        return request(root / "automation.sock", {"cmd": cmd, **args}, timeout=5)

    def wait_for_window():
        for _ in range(100):
            if process.poll() is not None:
                raise RuntimeError(f"Zitter exited with {process.returncode}")
            if (root / "automation.sock").exists() and ui("tree").get("views"):
                return
            time.sleep(.2)
        raise RuntimeError("The test workspace did not open")

    try:
        wait_for_window()
        toolbar = ui("tree")["views"]
        button = next(v for v in toolbar if v["name"] in ("Extensions", "Rozszerzenia"))
        time.sleep(1)
        def connect():
            clicked = ui("click", name=button["name"], window="Zitter")
            assert clicked["ok"], clicked
            time.sleep(.4)
            clicked = ui("click", name="Zitter Browser Bridge", index=0)
            assert clicked["ok"], clicked
            popup = "Zitter Browser Bridge"
            for _ in range(50):
                if any(w["visible"] and w["title"] == popup and w["width"] < 370
                       for w in ui("windows")["windows"]):
                    break
                time.sleep(.1)
            else:
                raise AssertionError("Bridge panel did not open")
            time.sleep(.4)
            assert not (state / "browser.json").exists(), "Opening the panel shared the profile"
            clicked = ui("click", window=popup, x=301, y=199)
            assert clicked["ok"] and clicked["web"], clicked
            for _ in range(60):
                if (state / "browser.json").exists():
                    break
                time.sleep(.1)
            else:
                raise AssertionError("The profile switch did not connect")
            assert ui("key", key="escape", window=popup)["ok"]

        if not install_clients:
            connect()
            asyncio.run(check_mcp(origin))
        opened = ui("key", key="comma", modifiers=["ctrl"], window="Zitter")
        assert opened["ok"], opened
        time.sleep(.6)
        windows = ui("windows")["windows"]
        settings = next((w for w in windows if w["visible"] and
                         w["title"].split(" — ")[-1] in ("Settings", "Ustawienia", "Preferences")), None)
        assert settings, windows
        window = settings["title"]
        def find_view(labels, role=None):
            views = ui("tree", window=window)["views"]
            return next((v for v in views if v["name"] in labels and
                         (role is None or v["role"] == role)), None)
        def click_view(view):
            assert view is not None, ui("tree", window=window)
            assert ui("click", window=window, x=view["x"] + view["width"] // 2,
                      y=view["y"] + view["height"] // 2)["ok"]
            time.sleep(.4)
        click_view(find_view(("AI Assistant", "AI assistant", "Asystent AI")))
        labels = ("Browser control from Claude and Codex", "Sterowanie z Claude i Codexa")
        def bridge_switch():
            return find_view(labels, "switch")
        if install_clients:
            def wait_button(labels):
                for _ in range(60):
                    view = find_view(labels, "button")
                    if view:
                        return view
                    time.sleep(.25)
                raise AssertionError((labels, [v["name"] for v in ui("tree", window=window)["views"]
                                               if v["role"] == "button"]))

            def installed(name):
                return wait_button((name + " · Installed", name + " · Zainstalowano"))

            for name in ("Codex", "Claude Code"):
                install = wait_button(("Add to " + name,
                                     "Dodaj do " + ("Codexa" if name == "Codex" else name)))
                click_view(install)
                ready = ("Ready. Open a new chat in " + name + ".",
                         "Gotowe. Otwórz nowy czat w " + name + ".")
                for _ in range(600):
                    if any(v["name"].splitlines()[:1] in ([ready[0]], [ready[1]])
                           for v in ui("tree", window=window)["views"]):
                        break
                    time.sleep(.5)
                else:
                    raise RuntimeError([v["name"] for v in ui("tree", window=window)["views"]])
                installed(name)
            assert (root / "NativeMessagingHosts/zitter.browser_bridge.json").is_file()
            for key in ("CODEX_HOME", "CLAUDE_CONFIG_DIR"):
                assert any("zitter-browser" in p.read_text(errors="replace") for p in (root / key).glob("*")
                           if p.is_file() and p.suffix in (".json", ".toml"))
            assert ui("key", key="escape", window=window)["ok"]
            time.sleep(.4)
            connect()
            asyncio.run(check_mcp(origin))
            assert ui("key", key="comma", modifiers=["ctrl"], window="Zitter")["ok"]
            time.sleep(.6)
            click_view(find_view(("AI Assistant", "AI assistant", "Asystent AI")))
            installed("Codex")
            installed("Claude Code")
            assert find_view(("Profile connected", "Profil połączony"))
        switch = bridge_switch()
        if screenshot:
            assert ui("shot", window=window, path=str(screenshot.resolve()))["ok"]
        click_view(switch)
        for _ in range(50):
            try:
                Client(endpoint(state), authkey=(state / "bridge.key").read_bytes()).close()
            except FileNotFoundError:
                break
            time.sleep(.1)
        else:
            raise RuntimeError("Bridge still connected after disabling it")
        session_file = root / "ContentWorkspaceSession.json"
        for _ in range(50):
            if json.loads(session_file.read_text(encoding="utf-8")).get(
                    "assistant", {}).get("browser_bridge") is False:
                break
            time.sleep(.1)
        else:
            raise RuntimeError("Bridge preference was not saved")
        assert ui("key", key="escape", window=window)["ok"]
        time.sleep(1)
        # A fresh browser with the saved preference must start without the action.
        process.terminate()
        process.wait(timeout=10)
        (root / "automation.sock").unlink(missing_ok=True)
        process = subprocess.Popen(process.args)
        wait_for_window()
        time.sleep(.6)
        if ui("click", name=button["name"], window="Zitter")["ok"]:
            time.sleep(.4)
            assert not ui("click", name="Zitter Browser Bridge")["ok"]
            assert ui("key", key="escape")["ok"]
        assert ui("key", key="comma", modifiers=["ctrl"], window="Zitter")["ok"]
        time.sleep(.6)
        click_view(find_view(("AI Assistant", "AI assistant", "Asystent AI")))
        if install_clients:
            installed("Codex")
            installed("Claude Code")
            config_file = root / "CLAUDE_CONFIG_DIR/.claude.json"
            config = json.loads(config_file.read_text(encoding="utf-8"))
            del config["mcpServers"]["zitter-browser"]
            config_file.write_text(json.dumps(config), encoding="utf-8")
            click_view(find_view(("AI Assistant", "AI assistant", "Asystent AI")))
            wait_button(("Add to Claude Code", "Dodaj do Claude Code"))
            installed("Codex")
        click_view(bridge_switch())
        assert ui("key", key="escape", window=window)["ok"]
        time.sleep(.4)
        # Re-enabling the component restores the opted-in profile. The agent can
        # subsequently start the same workspace without requesting a tab twice.
        import bridge
        from unittest.mock import patch
        with patch.object(bridge, "STATE", state), patch.object(bridge, "KEY", state / "bridge.key"):
            assert bridge.invoke("bridge_status")["connected"]
            process.terminate()
            process.wait(timeout=10)
            for _ in range(60):
                if not bridge.workspace_running(root):
                    break
                time.sleep(.1)
            spawn = subprocess.Popen
            def record_launch(*args, **kwargs):
                nonlocal process
                process = spawn(*args, **kwargs)
                return process
            with patch.object(bridge.subprocess, "Popen", side_effect=record_launch) as launches:
                opened = bridge.invoke("open_tab", url=origin + "/from-cold-start")
                assert opened["id"] and launches.call_count == 1
                assert bridge.invoke("bridge_status")["connected"] and launches.call_count == 1
        print("Browser bridge passed on the hidden Windows desktop.")
    finally:
        process.terminate()
        process.wait(timeout=10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--theme", choices=("light", "dark"), default="light")
    parser.add_argument("--screenshot", type=Path)
    parser.add_argument("--install-clients", action="store_true")
    args = parse_probe_args(parser, __file__)
    with tempfile.TemporaryDirectory(prefix="zitter-content-probe-bridge-") as directory:
        with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
            Thread(target=server.serve_forever, daemon=True).start()
            try:
                verify(Path(directory), f"http://127.0.0.1:{server.server_port}", args.theme,
                       args.screenshot, args.install_clients)
            finally:
                server.shutdown()
