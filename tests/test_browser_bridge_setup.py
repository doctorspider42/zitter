"""Recovery of the browser bridge's Python environment."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/browser-bridge"))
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
            (self.state / "adapter.version").write_text("2")
            self.assertFalse(setup_client.runtime_ready())
            (self.state / "adapter.version").write_text(setup_client.ADAPTER_VERSION)
            self.assertTrue(setup_client.runtime_ready())
            load.return_value.returncode = 1
            self.assertFalse(setup_client.runtime_ready())


if __name__ == "__main__":
    unittest.main()
