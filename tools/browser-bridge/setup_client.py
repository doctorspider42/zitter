"""Install Zitter's packaged MCP adapter for a single local agent client."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from bridge import STATE, save_target, saved_target

HERE = Path(__file__).resolve().parent
SERVER = "zitter-browser"


def run(args, timeout=60):
    return subprocess.run(args, cwd=Path.home(), stdin=subprocess.DEVNULL,
                          capture_output=True, text=True, encoding="utf-8", errors="replace",
                          timeout=timeout, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


@contextlib.contextmanager
def install_lock():
    STATE.mkdir(mode=0o700, parents=True, exist_ok=True)
    with (STATE / "client-install.lock").open("a+b") as lock:
        lock.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


def prepare_runtime():
    env = STATE / "venv"
    scripts = env / ("Scripts" if os.name == "nt" else "bin")
    suffix = ".exe" if os.name == "nt" else ""
    python = scripts / ("python" + suffix)
    command = scripts / ("zitter-browser-mcp" + suffix)
    host = scripts / ("zitter-browser-host" + suffix)
    if not python.is_file():
        if run([sys.executable, "-m", "venv", env], 120).returncode:
            raise RuntimeError("runtime")
    # Copy the module into the managed environment, including for the early
    # editable installation. Existing clients keep the same executable path.
    check = run([python, "-I", "-c",
                 "import mcp.server.fastmcp, sysconfig; print(sysconfig.get_path('purelib'))"])
    if check.returncode or not command.is_file() or not host.is_file():
        with tempfile.TemporaryDirectory(prefix="zitter-mcp-package-") as directory:
            for name in ("bridge.py", "pyproject.toml"):
                shutil.copyfile(HERE / name, Path(directory) / name)
            if run([python, "-m", "pip", "--disable-pip-version-check", "install",
                    "--no-input", directory], 240).returncode:
                raise RuntimeError("dependencies")
    else:
        dest = Path(check.stdout.strip()) / "bridge.py"
        if not dest.is_file() or dest.read_bytes() != (HERE / "bridge.py").read_bytes():
            tmp = dest.with_suffix(".update")
            shutil.copyfile(HERE / "bridge.py", tmp)
            os.replace(tmp, dest)
    (STATE / "adapter.version").write_text("2", encoding="ascii")
    return python, command


def registration(client, cli, command):
    if client == "codex":
        result = run([cli, "mcp", "get", SERVER, "--json"], timeout=15)
        if result.returncode:
            return "absent" if "no mcp server named" in result.stderr.lower() else "client"
        entry = json.loads(result.stdout)
        transport = entry["transport"]
    else:
        directory = Path(os.environ.get("CLAUDE_CONFIG_DIR") or Path.home())
        try:
            config = json.loads((directory / ".claude.json").read_text(encoding="utf-8"))
        except FileNotFoundError:
            return "absent"
        servers = config.get("mcpServers", {})
        if SERVER not in servers:
            return "absent"
        entry = transport = servers[SERVER]
    if (transport.get("type", "stdio") != "stdio" or transport.get("args")
            or Path(transport.get("command") or "") != command):
        return "conflict"
    if not entry.get("enabled", True):
        return "disabled"
    return "installed" if command.is_file() else "repair"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("client", choices=("codex", "claude"))
    parser.add_argument("cli", type=Path)
    parser.add_argument("hosts", type=Path, nargs="?")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not args.check and args.hosts is None:
        parser.error("hosts is required for installation")
    if sys.version_info < (3, 10):
        # Finder's PATH may resolve python3 to the old Xcode interpreter.
        if sys.platform == "darwin" and not os.environ.get("ZITTER_PYTHON_PATH"):
            for directory in ("/opt/homebrew/bin", "/usr/local/bin",
                              "/Library/Frameworks/Python.framework/Versions/Current/bin"):
                python = Path(directory) / "python3"
                if python.is_file() and os.access(python, os.X_OK):
                    check = run([python, "-I", "-S", "-c",
                                 "import sys; sys.exit(sys.version_info < (3, 10))"])
                    if check.returncode == 0:
                        os.execv(python, [str(python), "-BEs", *sys.argv])
        return "python"
    try:
        if args.check:
            relative = "Scripts/zitter-browser-mcp.exe" if os.name == "nt" else "bin/zitter-browser-mcp"
            status = registration(args.client, args.cli, STATE / "venv" / relative)
            if status == "installed" and not (STATE / "adapter.version").is_file():
                return "repair"
            return status
        with install_lock():
            python, command = prepare_runtime()
            register = run([python, "-BEs", HERE / "install.py", "--hosts-dir", args.hosts,
                            "--manifest", HERE.parent / "browser_bridge/manifest.json"])
            if register.returncode:
                return "host"
            if not saved_target():
                root = args.hosts.resolve().parent
                app = HERE.parent.parent / "zitter.exe"
                if sys.platform == "darwin":
                    import plistlib
                    bundle = next((p for p in HERE.parents if p.suffix == ".app"), None)
                    if bundle:
                        with (bundle / "Contents/Info.plist").open("rb") as info:
                            app = bundle / "Contents/MacOS" / plistlib.load(info)["CFBundleExecutable"]
                if app.is_file():
                    save_target({"app": str(app), "root": str(root),
                                 "explicit": root.name.startswith("zitter-content-probe-"),
                                 "prepared": (root / "ContentWorkspaceLayout").is_file()})
            status = registration(args.client, args.cli, command)
            if status != "absent":
                return status
            cmd = [args.cli, "mcp", "add"]
            if args.client == "claude":
                cmd.extend(["--scope", "user"])
            result = run([*cmd, SERVER, "--", command])
            if result.returncode or registration(args.client, args.cli, command) != "installed":
                return "client"
            return "installed"
    except RuntimeError as error:
        return str(error)
    except (OSError, ValueError, TypeError, AttributeError, KeyError, subprocess.SubprocessError):
        return "client"


if __name__ == "__main__":
    print(main())
