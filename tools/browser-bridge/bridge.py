"""Local native messaging host and stdio MCP adapter for Zitter."""
import argparse
from contextlib import contextmanager
import errno
import hashlib
import json
import os
from multiprocessing import AuthenticationError
from multiprocessing.connection import Client, Listener
from pathlib import Path
from queue import Queue
import struct
import sys
import subprocess
import tempfile
import time
import uuid
from threading import Thread


STATE = Path(os.environ.get("ZITTER_BROWSER_BRIDGE_DIR") or
             Path(os.environ.get("LOCALAPPDATA", Path.home())) / "ZitterBrowserBridge")
KEY = STATE / "bridge.key"
LIMIT = 16 * 1024 * 1024


def endpoint(state):
    if os.name == "nt":
        return r"\\.\pipe\zitter.browser." + hashlib.sha256(str(state).encode()).hexdigest()[:20]
    return str(state / "browser.sock")


def receive_browser(replies):
    # Disconnect also terminates an idle host waiting for an MCP client.
    while True:
        header = sys.stdin.buffer.read(4)
        if len(header) != 4:
            os._exit(0)
        size, = struct.unpack("=I", header)
        if size > LIMIT:
            os._exit(1)
        reply = sys.stdin.buffer.read(size)
        if len(reply) != size:
            os._exit(1)
        replies.put(reply)


def send_browser(body):
    sys.stdout.buffer.write(struct.pack("=I", len(body)) + body)
    sys.stdout.buffer.flush()


@contextmanager
def state_lock(name, wait):
    with (STATE / name).open("a+b") as lock:
        lock.seek(0)
        if os.name == "nt":
            import msvcrt
            deadline = time.monotonic() + (20 if wait else 0)
            while True:
                try:
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                    break
                except PermissionError:
                    if time.monotonic() >= deadline:
                        raise
                    time.sleep(.1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX | (0 if wait else fcntl.LOCK_NB))
        yield


def saved_target():
    try:
        return json.loads((STATE / "browser.json").read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}


def save_target(target):
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=STATE, delete=False) as file:
        json.dump(target, file)
    os.replace(file.name, STATE / "browser.json")


def host():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--bridge-app")
    parser.add_argument("--bridge-root")
    parser.add_argument("--bridge-explicit-root", action="store_true")
    parser.add_argument("--bridge-prepared", action="store_true")
    args, _ = parser.parse_known_args()
    replies = Queue()
    Thread(target=receive_browser, args=(replies,), daemon=True).start()
    target = None
    if args.bridge_app and args.bridge_root:
        send_browser(b'{"hello":true}')
        hello = json.loads(replies.get(timeout=10))
        profile = str(uuid.UUID(hello["profile"]))
        target = {"app": args.bridge_app, "root": args.bridge_root,
                  "explicit": args.bridge_explicit_root, "prepared": args.bridge_prepared,
                  "profile": profile}
        if hello.get("resume") and saved_target().get("profile") != profile:
            return
    with state_lock("host.lock", wait=False):
        if os.name != "nt":
            Path(endpoint(STATE)).unlink(missing_ok=True)
        with Listener(endpoint(STATE), authkey=KEY.read_bytes()) as listener:
            if target:
                save_target(target)
            send_browser(b'{"ready":true}')
            while True:
                try:
                    with listener.accept() as client:
                        body = client.recv_bytes(131072)
                        if json.loads(body).get("tool") == "bridge_status":
                            client.send_bytes(b'{"result":{"connected":true}}')
                            continue
                        send_browser(body)
                        client.send_bytes(replies.get(timeout=30))
                except (AuthenticationError, EOFError, OSError):
                    continue


def workspace_running(root):
    try:
        lock = (root / "WorkspaceLock").open("r+b")
    except FileNotFoundError:
        return False
    with lock:
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.lockf(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            if error.errno in (errno.EACCES, errno.EAGAIN, errno.EDEADLK):
                return True
            raise
    return False


def default_target():
    if os.name == "nt":
        return {"app": str(Path(os.environ["ProgramFiles"]) / "Zitter/zitter.exe"),
                "root": str(Path(os.environ["LOCALAPPDATA"]) / "Zitter Content")}
    app = Path("/Applications/Zitter.app")
    import plistlib
    with (app / "Contents/Info.plist").open("rb") as info:
        executable = plistlib.load(info)["CFBundleExecutable"]
    return {"app": str(app / "Contents/MacOS" / executable),
            "root": str(Path.home() / "Library/Application Support/Zitter Content")}


def connect_client():
    return Client(endpoint(STATE), authkey=KEY.read_bytes())


def start_browser():
    try:
        return connect_client()
    except (FileNotFoundError, ConnectionRefusedError):
        pass
    with state_lock("launch.lock", wait=True):
        try:
            return connect_client()
        except (FileNotFoundError, ConnectionRefusedError):
            return launch_and_connect()


def spawn_browser(args):
    if os.name == "nt":
        import win32api
        import win32service
        from win32com.client import GetObject
        desktop = win32service.GetThreadDesktop(win32api.GetCurrentThreadId())
        name = win32service.GetUserObjectInformation(desktop, win32service.UOI_NAME)
        if name.casefold() == "default":
            # The MCP client can terminate its entire Windows job on disconnect.
            # Start the user-facing app through the local Windows process provider.
            services = GetObject(r"winmgmts:root/cimv2")
            browser = services.Get("Win32_Process")
            startup = services.Get("Win32_ProcessStartup").SpawnInstance_()
            startup.Properties_("WinstationDesktop").Value = "WinSta0\\Default"
            params = browser.Methods_("Create").InParameters.SpawnInstance_()
            params.Properties_("CommandLine").Value = subprocess.list2cmdline(args)
            params.Properties_("ProcessStartupInformation").Value = startup
            result = browser.ExecMethod_("Create", params)
            if result.Properties_("ReturnValue").Value:
                raise RuntimeError("Windows could not start the saved Zitter executable.")
            return
    # Keep private desktop sessions on their own desktop.
    subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, start_new_session=os.name != "nt")


def launch_and_connect():
    target = saved_target() or default_target()
    root = Path(target["root"])
    running = workspace_running(root)
    if not running:
        program = Path(target["app"])
        if not program.is_absolute() or not program.is_file():
            raise RuntimeError("The saved Zitter executable is missing. Open Zitter and connect this profile again.")
        args = [str(program)]
        if target.get("explicit"):
            args.extend(["--zitter-content-workspace", f"--zitter-content-workspace-root={root}",
                         "--zitter-content-restore-extensions"])
            if target.get("prepared"):
                args.append("--zitter-content-open-prepared-workspace")
        spawn_browser(args)
    deadline = time.monotonic() + (2 if running else 12)
    while time.monotonic() < deadline:
        try:
            return connect_client()
        except (FileNotFoundError, ConnectionRefusedError):
            time.sleep(.15)
    if not workspace_running(root):
        raise RuntimeError("Zitter did not start or could not open the saved workspace.")
    raise RuntimeError("Zitter is running. Enable browser control in AI Assistant settings, then open Zitter Browser Bridge in the extensions menu and turn on the profile switch.")


def invoke(tool, **params):
    try:
        connection = start_browser() if tool in ("bridge_status", "list_tabs", "open_tab") else connect_client()
    except (FileNotFoundError, ConnectionRefusedError) as error:
        raise RuntimeError("No profile connected. Use launch_browser to start or reconnect to Zitter.") from error
    with connection:
        connection.send_bytes(json.dumps({"tool": tool, **params}, ensure_ascii=False).encode())
        if not connection.poll(25):
            raise TimeoutError("Zitter did not reply. Check the tab before retrying.")
        response = json.loads(connection.recv_bytes(LIMIT))
    if "error" in response:
        raise ValueError(response["error"])
    return response["result"]


def mcp():
    import base64
    from mcp.server.fastmcp import FastMCP, Image
    from typing import Literal

    class BrowserServer(FastMCP):
        async def call_tool(self, name, arguments):
            # Reject extras and coercions before FastMCP drops unknown fields
            # or converts strings and booleans to integer tab IDs.
            if name == "lastpass_fill" and (
                not isinstance(arguments, dict) or set(arguments) != {"tab"}
                or type(arguments["tab"]) is not int or not 1 <= arguments["tab"] <= 2147483647
            ):
                raise ValueError("LastPass requires only a tab ID.")
            return await super().call_tool(name, arguments)

    server = BrowserServer("Zitter Browser")

    @server.tool()
    def launch_browser() -> dict[str, bool]:
        """Start Zitter if closed and wait for the previously shared profile to connect."""
        return invoke("bridge_status")

    @server.tool()
    def list_tabs() -> list[dict[str, object]]:
        """List tabs in the connected Zitter profile, with their IDs and URLs."""
        return invoke("list_tabs")

    @server.tool()
    def open_tab(url: str) -> dict[str, object]:
        """Open an HTTP(S) page in a new tab."""
        return invoke("open_tab", url=url)

    @server.tool()
    def navigate(tab: int, url: str) -> dict[str, object]:
        """Navigate a tab to an HTTP(S) URL."""
        return invoke("navigate", tab=tab, url=url)

    @server.tool()
    def activate_tab(tab: int) -> dict[str, object]:
        """Select a tab."""
        return invoke("activate_tab", tab=tab)

    @server.tool()
    def close_tab(tab: int) -> dict[str, object]:
        """Close a tab by ID."""
        return invoke("close_tab", tab=tab)

    @server.tool()
    def tab_navigation(tab: int, action: Literal["back", "forward", "reload"]) -> dict[str, object]:
        """Go back, go forward, or reload a tab."""
        return invoke(action, tab=tab)

    @server.tool()
    def read_page(tab: int) -> dict[str, object]:
        """Read page text and interactive elements. Use IDs from the latest read."""
        return invoke("read_page", tab=tab)

    @server.tool()
    def click(tab: int, element: str) -> dict[str, object]:
        """Click an element from read_page."""
        return invoke("click", tab=tab, element=element)

    @server.tool()
    def lastpass_fill(tab: int) -> dict[str, bool]:
        """Request LastPass autofill on the active HTTPS tab. Zitter reuses the user's approval
        for a specific login in this profile on this exact origin or asks the user to choose one.
        Only the request is acknowledged. Let the user finish signing in. This tool cannot read or
        save passwords, choose a login or grant permission."""
        result = invoke("lastpass_fill", tab=tab)
        if not isinstance(result, dict) or result.get("requested") is not True:
            raise RuntimeError("Zitter did not confirm the LastPass request.")
        return {"requested": True}

    @server.tool()
    def fill(tab: int, element: str, text: str) -> dict[str, object]:
        """Replace text in an editable field."""
        return invoke("type", tab=tab, element=element, text=text)

    @server.tool()
    def select_option(tab: int, element: str, value: str) -> dict[str, object]:
        """Choose a select option by value or label."""
        return invoke("select", tab=tab, element=element, value=value)

    @server.tool()
    def scroll(tab: int, dy: int, dx: int = 0, element: str = "") -> dict[str, object]:
        """Scroll the page or a named element in CSS pixels."""
        return invoke("scroll", tab=tab, dy=dy, dx=dx, element=element)

    @server.tool()
    def screenshot() -> Image:
        """Capture the visible tab of the connected profile."""
        data = invoke("screenshot")
        return Image(data=base64.b64decode(data), format="jpeg")

    server.run()
