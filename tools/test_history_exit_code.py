import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read(path):
    return path.read_text(encoding="utf-8")


class HistoryExitCodeInSync(unittest.TestCase):
    def test_no_repair_code(self):
        history = read(ROOT / "tools" / "history" / "main_cli.go")
        written = re.search(r"errors\.Is\(err,\s*errNoRepair\)\s*\{\s*os\.Exit\((\d+)\)", history)
        self.assertTrue(written, "errNoRepair's os.Exit not found in tools/history/main_cli.go")
        expected = re.search(r"\bkHistoryNoRepairCode\s*=\s*(\d+)\s*;", read(ROOT / "launcher" / "src" / "main.cpp"))
        self.assertTrue(expected, "kHistoryNoRepairCode not found in launcher/src/main.cpp")
        self.assertEqual(written.group(1), expected.group(1))
        self.assertIn(f"exit code {written.group(1)} when it plays as it is", history)


if __name__ == "__main__":
    unittest.main()
