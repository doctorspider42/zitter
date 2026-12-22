import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "check_content_defaults", ROOT / "tools/check_content_defaults.py")
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)

MOJOM = """struct NetworkContextFilePaths {
  // A comment; with a semicolon.
  mojo_base.mojom.FilePath? cookies;
};
struct NetworkContextParams {
  [EnableIf=is_win]
  bool enable_zstd = false;
  array<string> hosts;
};
"""
TABLE = """## NetworkContextFilePaths
| `cookies` | Set | |
## NetworkContextParams
| `enable_zstd` | Set | |
| `hosts` | Default | |
"""


class ContentDefaultsTests(unittest.TestCase):
    def test_complete_table_passes(self):
        self.assertEqual(check.problems(MOJOM, TABLE), [])

    def test_new_and_removed_fields_are_reported(self):
        self.assertEqual(
            check.problems(MOJOM.replace("hosts", "domains"), TABLE),
            ["NetworkContextParams.domains: not classified",
             "NetworkContextParams.hosts: no longer exists"])

    def test_unknown_state_is_rejected(self):
        with self.assertRaises(ValueError):
            check.problems(MOJOM, TABLE.replace("Default", "Maybe"))
