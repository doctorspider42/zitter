#!/usr/bin/env python3
"""Verify that an approved extension can save files on ordinary macOS startup.

The extension saves four files: an HTTP URL, a data: URL and its own blob: URL
through downloads.download, and a blob from its own page through <a download>.
"""

import argparse
import base64
from hashlib import sha256
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import plistlib
import subprocess
from tempfile import TemporaryDirectory
from threading import Event, Thread
from urllib.parse import unquote

from content_file_keychain_fixture import compile_file_keychain_fixture, file_keychain_environment
from macos_signing import BUNDLE_ID
from verify_content_fresh_startup import verify_startup
from verify_content_upgrade import run_profile
from verify_content_workspace_session import make_signing_key, seed_approved_receiver, sign_fixture


HTTP_PAYLOAD = b"Zitter extension HTTP download\n"
EXPECTED = {
    "api-http.txt": HTTP_PAYLOAD,
    "api-data.txt": b"Zitter extension data\n",
    "api-blob.txt": b"Zitter extension blob\n",
    "page-blob.txt": b"Zitter extension page\n",
}
CASES = {"http": "api-http.txt", "data": "api-data.txt",
         "apiBlob": "api-blob.txt", "pageBlob": "page-blob.txt"}


class Fixture(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        self.server.requests.append(self.path)
        content_type = "text/html"
        if self.path.startswith("/result/"):
            self.server.result = self.path
            self.server.completed.set()
            body = b""
        elif self.path == "/file/api-http.txt":
            content_type, body = "text/plain", HTTP_PAYLOAD
        elif self.path.startswith("/extension-downloads/"):
            body = b"<!doctype html><title>Extension download fixture</title>"
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


WAIT = """
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const summary = item => item ? `${item.state}:${(item.filename || '').split('/').pop()}:${item.error || ''}`
                             : 'none';
async function finished(id) {
  for (let i = 0; i < 100; i++) {
    const [item] = await chrome.downloads.search({id});
    if (item && item.state !== 'in_progress') return item;
    await sleep(100);
  }
  return {state: 'timeout'};
}
"""


def package(signer, directory):
    directory.mkdir()
    key = directory / "key.der"
    public = make_signing_key("openssl", key)
    digest = sha256(public).hexdigest()
    extension_id = digest[:32].translate(str.maketrans("0123456789abcdef", "abcdefghijklmnop"))
    manifest = {
        "manifest_version": 3,
        "name": "Extension download fixture",
        "version": "1.0",
        "key": base64.b64encode(public).decode("ascii"),
        "permissions": ["downloads"],
        "host_permissions": ["http://127.0.0.1/*"],
        "background": {"service_worker": "worker.js"},
        "content_scripts": [{
            "matches": ["http://127.0.0.1/extension-downloads/*"], "js": ["content.js"],
            "run_at": "document_idle",
        }],
    }
    (directory / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    (directory / "worker.js").write_text(WAIT + """
let pageDone;
chrome.runtime.onMessage.addListener((message, sender, reply) => {
  if (message?.command === 'page-downloads' && sender.id === chrome.runtime.id) {
    pageDone?.(message.results);
    return;
  }
  if (message?.command !== 'run-downloads') return;
  (async () => {
    const results = {};
    const attempt = async (name, options) => {
      try {
        results[name] = summary(await finished(await chrome.downloads.download(options)));
      } catch (error) {
        results[name] = 'error:' + error;
      }
    };
    await attempt('http', {url: message.origin + '/file/api-http.txt'});
    await attempt('data', {url: 'data:text/plain,Zitter%20extension%20data%0A',
                           filename: 'api-data.txt'});
    const page = new Promise(resolve => pageDone = resolve);
    await chrome.tabs.create({url: chrome.runtime.getURL('save.html')});
    Object.assign(results, await Promise.race(
        [page, sleep(10000).then(() => ({page: 'timeout'}))]));
    reply(results);
  })().catch(error => reply({error: String(error)}));
  return true;
});
""", encoding="utf-8")
    (directory / "save.html").write_text(
        '<!doctype html><title>Save</title><body><script src="save.js"></script>',
        encoding="utf-8")
    (directory / "save.js").write_text(WAIT + """
(async () => {
  const results = {};
  const blob = text => URL.createObjectURL(new Blob([text], {type: 'text/plain'}));
  try {
    const id = await chrome.downloads.download(
        {url: blob('Zitter extension blob\\n'), filename: 'api-blob.txt'});
    results.apiBlob = summary(await finished(id));
  } catch (error) {
    results.apiBlob = 'error:' + error;
  }
  const known = new Set((await chrome.downloads.search({})).map(item => item.id));
  const link = document.createElement('a');
  link.href = blob('Zitter extension page\\n');
  link.download = 'page-blob.txt';
  document.body.append(link);
  link.click();
  let saved;
  for (let i = 0; i < 100 && !saved; i++) {
    saved = (await chrome.downloads.search({})).find(
        item => !known.has(item.id) && item.state !== 'in_progress');
    if (!saved) await sleep(100);
  }
  results.pageBlob = summary(saved);
  chrome.runtime.sendMessage({command: 'page-downloads', results});
})();
""", encoding="utf-8")
    expected = json.dumps({name: f"complete:{file}:" for name, file in CASES.items()})
    (directory / "content.js").write_text(f"""
chrome.runtime.sendMessage({{command: 'run-downloads', origin: location.origin}}, results => {{
  const expected = {expected};
  const passed = results && Object.entries(expected).every(([key, value]) => results[key] === value);
  fetch('/result/work/' + (passed ? 'passed' : 'failed/' + encodeURIComponent(
      JSON.stringify(results ?? chrome.runtime.lastError?.message ?? 'no reply'))));
}});
""", encoding="utf-8")
    files = ("manifest.json", "worker.js", "content.js", "save.html", "save.js")
    archive = sign_fixture(signer, directory, key, "fixture.crx", files=files)
    key.unlink()
    return extension_id, digest, archive, files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("--crx-signer", type=Path,
                        help="Chromium's crx3_build_action (default: next to the app)")
    parser.add_argument("--scratch", type=Path, help="Directory for the temporary app copy")
    args = parser.parse_args()
    signer = (args.crx_signer or args.app.resolve().parent.parent /
              ".chromium/src/out/ZitterContentBundle/crx3_build_action").resolve(strict=True)
    with (TemporaryDirectory(prefix="zitter-extension-downloads-", dir=args.scratch) as directory,
          TemporaryDirectory(prefix="zitter-content-probe-") as profile,
          ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server):
        work, root = Path(directory).resolve(), Path(profile).resolve()
        app = work / "Zitter.app"
        # Seal the outer browser so its ordinary-startup plist is read without a switch.
        subprocess.run(["/bin/cp", "-cRp", args.app.resolve(strict=True), app],
                       check=True, timeout=90)
        plist = app / "Contents/Info.plist"
        info = plistlib.loads(plist.read_bytes())
        info.update(CFBundleIdentifier=BUNDLE_ID, ZitterUsePreparedWorkspace=True)
        plist.write_bytes(plistlib.dumps(info))
        subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", app],
                       check=True, timeout=90)
        library = compile_file_keychain_fixture(work)
        env = dict(file_keychain_environment(library), ZITTER_CONTENT_STARTUP_TRIAL_ROOT=str(root))
        verify_startup(app / "Contents/MacOS/Zitter Content Lab", root, env)
        installed = package(signer, work / "package")
        seed_approved_receiver(root / "keychain-work", installed)
        server.completed = Event()
        server.requests = []
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        session_path = root / "ContentKeychainWorkspaceSession.json"
        before = {path for path in root.rglob("*.txt")}
        try:
            session = json.loads(session_path.read_text())
            session["active_workspace"] = "work"
            session["work"].update(active=0, tabs=[{
                "url": f"http://127.0.0.1:{server.server_port}/extension-downloads/work",
                "title": "Extension download fixture",
            }])
            session_path.write_text(json.dumps(session))
            try:
                run_profile(app, env, server, "work", seed=False)
            except ValueError as error:
                raise SystemExit(unquote(str(error)).split("\n")[0]) from error
        finally:
            server.shutdown()
            thread.join()
        saved = {path.name: path for path in root.rglob("*.txt") if path not in before}
        for name, payload in EXPECTED.items():
            if name not in saved or saved[name].read_bytes() != payload:
                raise SystemExit(f"{name} was not saved with its content: {sorted(saved)}")
        print("An extension saved HTTP, data: and its own blob: URLs through downloads.download")
        print("An extension page saved its own blob through <a download>")


if __name__ == "__main__":
    main()
