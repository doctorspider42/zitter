"""Measure fresh probe startup on a separate desktop. OS caches may be warm.

Window discovery and compositor capture are automation milestones, not DWM
presentation. CPU and working set cover the browser process only.
"""
import argparse
import ctypes
from contextlib import contextmanager
from http.server import ThreadingHTTPServer
import threading
import json
from pathlib import Path
import statistics
import subprocess
import sys
import time

from verify_content_automation import expect, request, temporary_workspace
from windows_test_desktop import parse_probe_args


class Memory(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32), ("faults", ctypes.c_uint32),
                ("peak", ctypes.c_size_t), ("working", ctypes.c_size_t),
                ("other", ctypes.c_size_t * 6)]


def resources(process):
    handle = ctypes.c_void_p(int(process._handle))
    times = (ctypes.c_uint64 * 4)()
    memory = Memory()
    memory.size = ctypes.sizeof(memory)
    if not ctypes.windll.kernel32.GetProcessTimes(
            handle, *(ctypes.byref(times, i * 8) for i in range(4))):
        raise ctypes.WinError()
    if not ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(memory), memory.size):
        raise ctypes.WinError()
    return dict(cpu_ms=(times[2] + times[3]) / 10000, working_mib=memory.working / 2**20)


def seed_timeline(root, scenario):
    if scenario == "pins":
        from verify_content_large_session import seed_large_session
        seed_large_session(root, "https://example.invalid", blank_tabs=True)
        return
    if scenario in ("empty", "reopen"):
        return
    path = root / "ContentWorkspaceSession.timeline.jsonl"
    now = int(time.time() * 1000)
    if scenario == "invalid":
        path.write_text(json.dumps(dict(t=now, w="work", p="personal", a=0,
                                        tabs=[["https://example.invalid/", "wrong profile"]])),
                        encoding="utf-8")
        return
    tabs = [[f"https://example.invalid/tab/{i}", f"History entry {i}"] for i in range(100)]
    with path.open("w", encoding="utf-8") as file:
        for i in range(3000):
            if scenario == "changing":
                # Rotate one URL and rename a second tab on every frame.
                tabs[i % 100] = [f"https://example.invalid/tab/{i}", f"History entry {i}"]
                tabs[(i + 33) % 100][1] = f"Updated title {i}"
            file.write(json.dumps(dict(t=now - (3000 - i) * 1000, w="work", p="work",
                                       a=i % len(tabs), tabs=tabs)) + "\n")


@contextmanager
def populated_workspace(exe):
    """Use a successful clean shutdown to seed two real encrypted profiles."""
    from verify_content_workspace_session import (
        MARKER, SESSION_FILE, WINDOWS_LOCAL_STATE, WorkspaceFixture, launch,
        new_wrapped_windows_key, seed_session,
    )
    with temporary_workspace() as directory, ThreadingHTTPServer(("127.0.0.1", 0), WorkspaceFixture) as server:
        root = Path(directory).resolve()
        origin = f"http://127.0.0.1:{server.server_port}"
        (root / SESSION_FILE).write_text(json.dumps(seed_session(origin)), encoding="utf-8")
        (root / WINDOWS_LOCAL_STATE).write_text(json.dumps({
            "os_crypt": {"encrypted_key": new_wrapped_windows_key()}}), encoding="utf-8")
        server.requests = []
        server.reopening = False
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            result = launch(exe, root, origin)
            if result.returncode or MARKER not in result.stdout:
                raise RuntimeError(f"Seeding failed: {result.stderr}")
            server.reopening = True
            yield root
        finally:
            server.shutdown()


def trial(exe, scenario):
    with (populated_workspace(exe) if scenario == "reopen" else temporary_workspace()) as directory:
        root = Path(directory).resolve()
        seed_timeline(root, scenario)
        endpoint = root / "automation.sock"
        start = time.perf_counter()
        process = subprocess.Popen(
            [exe, "--zitter-content-workspace", f"--zitter-content-workspace-root={root}",
             "--zitter-automation"], creationflags=subprocess.CREATE_NO_WINDOW,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            while time.perf_counter() - start < 40 and process.poll() is None:
                try:
                    windows = request(endpoint, {"cmd": "windows"}, 1).get("windows", [])
                except OSError:
                    windows = []
                main = next((w for w in windows if w["visible"] and w["title"] == "Zitter"), None)
                if main:
                    break
                time.sleep(.005)
            else:
                raise RuntimeError(f"No window, exit code {process.poll()}")
            window = time.perf_counter()
            expect(request(endpoint, {"cmd": "shot", "window": main["id"],
                                      "path": str(root / "frame.png"), "scale": 1}), "shot")
            capture = time.perf_counter()
            samples = []
            for _ in range(20):
                before = time.perf_counter()
                expect(request(endpoint, {"cmd": "ping"}), "ping")
                samples.append((time.perf_counter() - before) * 1000)
                time.sleep(.025)
            result = dict(window_ms=(window - start) * 1000, capture_ms=(capture - start) * 1000,
                          ping_ms=statistics.median(samples), **resources(process))
            if scenario == "invalid":
                path = root / "ContentWorkspaceSession.timeline.jsonl"
                if json.loads(path.read_text(encoding="utf-8"))["p"] != "personal":
                    raise AssertionError("Invalid timeline was overwritten")
            return result
        finally:
            if process.poll() is None:
                subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                               capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            process.wait(15)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--compare-exe", type=Path,
                        help="Alternate two builds, reversing order on each pair of trials")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--scenario", choices=["empty", "large", "changing", "pins", "invalid", "reopen"], default="empty")
    args = parse_probe_args(parser, __file__)
    if sys.platform != "win32" or args.runs < 1:
        parser.error("requires Windows and at least one run")
    builds = [args.exe.resolve(strict=True)]
    if args.compare_exe:
        other = args.compare_exe.resolve(strict=True)
        if builds[0].samefile(other):
            parser.error("comparison requires two different executables")
        builds.append(other)
    samples = {exe: [] for exe in builds}
    for i in range(args.runs):
        for exe in (builds if i % 2 == 0 else reversed(builds)):
            samples[exe].append(trial(exe, args.scenario))
    reports = [{"scenario": args.scenario, "exe": str(exe), "bytes": exe.stat().st_size,
                "runs": runs, "median": {
                    key: statistics.median(row[key] for row in runs) for key in runs[0]}}
               for exe, runs in samples.items()]
    print(json.dumps(reports if args.compare_exe else reports[0], indent=2))
