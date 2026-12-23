from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from stage_content_embedder import allowed_chrome_input


class ChromeInputsTest(unittest.TestCase):
    def test_only_metadata_and_pgo_profiles_are_allowed(self):
        for path in ("chrome/VERSION", "chrome/build/mac-arm.pgo.txt",
                     "chrome/build/pgo_profiles/chrome-mac-arm-8154-1-a-b.profdata"):
            self.assertTrue(allowed_chrome_input(path), path)
        for path in ("chrome/browser/browser.cc", "chrome/build/pgo_profiles/x/y.profdata",
                     "chrome/build/pgo_profiles/a.py", "chrome/build/mac-arm.pgo.txt.cc"):
            self.assertFalse(allowed_chrome_input(path), path)


if __name__ == "__main__":
    unittest.main()
