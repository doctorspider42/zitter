"""Recovery of the browser bridge's Python environment and tool contracts."""
import importlib.util
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/browser-bridge"))
import bridge  # noqa: E402
import setup_client  # noqa: E402

VALUE = "0081;00000000;Zitter;"


class BrowserBridgeSetupTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.state = Path(directory.name)
        self.env = self.state / "venv"
        self.library = self.env / "lib/python3/site-packages/native.so"
        self.library.parent.mkdir(parents=True)
        self.library.touch()
        patcher = mock.patch.object(setup_client, "STATE", self.state)
        patcher.start()
        self.addCleanup(patcher.stop)

    def quarantine(self, path):
        subprocess.run(["/usr/bin/xattr", "-w", setup_client.QUARANTINE, VALUE, path], check=True)

    @unittest.skipUnless(sys.platform == "darwin", "macOS quarantine")
    def test_releases_only_native_libraries(self):
        other = self.library.with_name("module.py")
        other.touch()
        self.library.with_name("clean.so").touch()
        self.quarantine(self.library)
        self.quarantine(other)
        self.assertEqual(setup_client.quarantined_libraries(self.env), [self.library])
        setup_client.release_libraries(self.env)
        self.assertEqual(setup_client.quarantined_libraries(self.env), [])
        attributes = subprocess.run(["/usr/bin/xattr", other], capture_output=True, text=True).stdout
        self.assertIn(setup_client.QUARANTINE, attributes)

    @unittest.skipUnless(sys.platform == "darwin", "macOS quarantine")
    def test_check_does_not_load_a_quarantined_library(self):
        (self.state / "adapter.version").write_text(setup_client.ADAPTER_VERSION)
        self.quarantine(self.library)
        with mock.patch.object(setup_client, "import_adapter") as load:
            self.assertFalse(setup_client.runtime_ready())
        load.assert_not_called()

    def test_runtime_needs_current_version_and_working_import(self):
        with mock.patch.object(setup_client, "import_adapter") as load:
            load.return_value.returncode = 0
            self.assertFalse(setup_client.runtime_ready())
            (self.state / "adapter.version").write_text("3")
            self.assertFalse(setup_client.runtime_ready())
            (self.state / "adapter.version").write_text(setup_client.ADAPTER_VERSION)
            self.assertTrue(setup_client.runtime_ready())
            load.return_value.returncode = 1
            self.assertFalse(setup_client.runtime_ready())


class BrowserBridgeLastPassTests(unittest.IsolatedAsyncioTestCase):
    @unittest.skipUnless(importlib.util.find_spec("mcp"), "requires the bridge's MCP package")
    async def test_only_integer_tab_and_request_acknowledgement_cross_mcp(self):
        from mcp.server.fastmcp import FastMCP
        with mock.patch.object(FastMCP, "run", autospec=True) as start:
            bridge.mcp()
        server = start.call_args.args[0]
        tool, = [t for t in await server.list_tools() if t.name.startswith("lastpass")]
        self.assertEqual(tool.name, "lastpass_fill")
        self.assertEqual(tool.inputSchema["required"], ["tab"])
        self.assertEqual(set(tool.inputSchema["properties"]), {"tab"})
        with mock.patch.object(bridge, "invoke", return_value={"requested": True, "other": "ignored"}) as call:
            for invalid in [{}, {"tab": True}, {"tab": "3"}, {"tab": 1.1}, {"tab": 0},
                            {"tab": 3, "action": "save"}, {"tab": 3, "url": "https://example.test/"},
                            {"tab": 3, "remember": True}, {"tab": 3, "origin": "https://example.test"},
                            {"tab": 3, "login": "selected"}]:
                with self.assertRaises(ValueError):
                    await server.call_tool(tool.name, invalid)
            response = await server.call_tool(tool.name, {"tab": 3})
            self.assertIn("requested", str(response))
            self.assertNotIn("ignored", str(response))
            call.assert_called_once_with("lastpass_fill", tab=3)

    @unittest.skipUnless(shutil.which("node"), "requires Node to test the extension worker")
    def test_worker_requests_only_fill_and_rechecks_protected_documents(self):
        worker = Path(__file__).resolve().parents[1] / "chromium/browser_bridge/background.js"
        fixture = """
            import assert from "node:assert/strict";
            function importScripts() {}
            function pageAction() {}
            const self = {addEventListener() {}};
            const calls = [];
            const visible = {id: 5, active: true, url: "https://example.test/", zitterDocumentId: "doc1"};
            const hidden = {id: 5, active: true};
            let current = visible, next = visible, documentId = "doc1";
            const chrome = {
              runtime: {onConnect: {addListener() {}}},
              storage: {local: {get: async () => ({})}},
              tabs: {
                get: async () => current, query: async () => [current],
                zitterLastPassFill: async (...args) => { calls.push(args); return {other: "ignored"}; }
              },
              scripting: {executeScript: async ({target}) => {
                assert.deepEqual(target, {tabId: 5, documentIds: ["doc1"]});
                calls.push("execute");
                current = next;
                return [{documentId, result: {text: "fixture"}}];
              }}
            };
        """
        checks = """
            const fill = {tool: "lastpass_fill", tab: 5};
            for (const bad of [{tab: true}, {tab: "5"}, {tab: -1}, {tab: 1.5}, {tab: 2147483648},
                               {url: visible.url}, {text: "save"}, {element: "field"},
                               {remember: true}, {origin: "https://example.test"}, {login: "selected"}])
              await assert.rejects(perform({...fill, ...bad}), /only a tab ID/);
            for (const tool of ["lastpass_read", "lastpass_allow", "lastpass_revoke"])
              await assert.rejects(perform({tool, tab: 5}), /Unknown/);
            assert.deepEqual(await perform(fill), {requested: true});
            assert.deepEqual(calls, [[5]]);
            calls.length = 0;
            for (const url of [undefined, "invalid", "https://lastpass.com/", "https://vault.lastpass.eu./"]) {
              current = {...visible, url, title: "hidden"};
              assert.deepEqual(await perform({tool: "list_tabs"}), [hidden]);
              for (const tool of ["read_page", "type", "click", "scroll", "select", "screenshot"])
                await assert.rejects(perform({tool, tab: 5}), /unprotected/);
            }
            current = {...visible, zitterDocumentId: undefined};
            await assert.rejects(perform({tool: "click", tab: 5}), /document/);
            assert.deepEqual(calls, []);
            for (next of [hidden, {...visible, zitterDocumentId: "doc2"}]) {
              current = visible;
              await assert.rejects(perform({tool: "read_page", tab: 5}), /unprotected|document changed/);
            }
            current = next = visible;
            documentId = "doc2";
            await assert.rejects(perform({tool: "read_page", tab: 5}), /document changed/);
            documentId = "doc1";
            assert.deepEqual(await perform({tool: "read_page", tab: 5}), {text: "fixture"});
            assert.deepEqual(calls, ["execute", "execute", "execute", "execute"]);
        """
        subprocess.run(["node", "--input-type=module"], input=fixture + worker.read_text() + checks,
                       text=True, check=True, timeout=15)


if __name__ == "__main__":
    unittest.main()
