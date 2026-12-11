"""Register the local native host for Zitter's built-in browser bridge. Run with the bridge venv."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import secrets
import sysconfig

from bridge import KEY, STATE

HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts-dir", type=Path, help="NativeMessagingHosts directory beside the Zitter profiles")
    parser.add_argument("--manifest", type=Path,
                        default=HERE.parents[1] / "chromium/browser_bridge/manifest.json")
    args = parser.parse_args()
    if os.name != "nt" and not args.hosts_dir:
        parser.error("--hosts-dir is required on macOS")
    os.umask(0o077)
    STATE.mkdir(mode=0o700, parents=True, exist_ok=True)
    if not KEY.exists():
        with KEY.open("xb") as stream:
            stream.write(secrets.token_bytes(32))
    program = Path(sysconfig.get_path("scripts")) / ("zitter-browser-host.exe" if os.name == "nt" else "zitter-browser-host")
    if not program.is_file():
        parser.error("Install this package into the current Python environment first.")
    bundled = args.manifest
    public = base64.b64decode(json.loads(bundled.read_text(encoding="utf-8"))["key"], validate=True)
    extension = hashlib.sha256(public).hexdigest()[:32].translate(str.maketrans("0123456789abcdef", "abcdefghijklmnop"))
    directory = args.hosts_dir or STATE
    directory.mkdir(parents=True, exist_ok=True)
    manifest = directory / "zitter.browser_bridge.json"
    origins = {f"chrome-extension://{extension}/"}
    # Preserve the locally authorized CRX for users still running an older Zitter.
    if manifest.is_file():
        previous = json.loads(manifest.read_text(encoding="utf-8"))
        if previous.get("path") == str(program):
            origins.update(previous.get("allowed_origins", []))
    manifest.write_text(json.dumps({
        "name": "zitter.browser_bridge", "description": "Zitter Browser Bridge",
        "path": str(program), "type": "stdio",
        "allowed_origins": sorted(origins),
    }), encoding="utf-8")
    if os.name == "nt" and not args.hosts_dir:
        import winreg
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r"Software\Zitter\NativeMessagingHosts\zitter.browser_bridge") as key:
            winreg.SetValueEx(key, "", 0, winreg.REG_SZ, str(manifest))
    print(manifest)


if __name__ == "__main__":
    main()
