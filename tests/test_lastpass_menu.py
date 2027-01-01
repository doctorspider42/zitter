"""Exercise LastPass menu selection without a browser or a real vault."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
COMPILER = shutil.which("c++") or shutil.which("clang++")


class LastPassMenuTests(unittest.TestCase):
    @unittest.skipUnless(COMPILER, "requires a C++20 compiler")
    def test_fill_menu(self):
        with tempfile.TemporaryDirectory() as output:
            binary = Path(output, "lastpass_menu_test.exe")
            subprocess.run([
                COMPILER, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                "-I", ROOT, ROOT / "tests/fixtures/lastpass_menu_test.cc",
                ROOT / "chromium/content_embedder/lastpass_menu.cc", "-o", binary,
            ], check=True)
            subprocess.run([binary], check=True)
