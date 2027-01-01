import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / os.environ.get("MACHINE_INVENTORY", "build/tools/machine-inventory")
AIR = " model=MacBookAir7,2 input=xhci topcase=05ac:0291 scale_hint=1"


class MachineInventoryTests(unittest.TestCase):
    def setUp(self):
        fixture = tempfile.TemporaryDirectory()
        self.addCleanup(fixture.cleanup)
        self.dmi = Path(fixture.name)
        for name in ("sys_vendor", "board_vendor"):
            (self.dmi / name).write_bytes(b"Apple Inc.\n")
        (self.dmi / "product_name").write_bytes(b"MacBookAir7,2\n")
        (self.dmi / "board_name").write_bytes(b"Mac-937CB26E2E02BB01\n")
        (self.dmi / "product_serial").write_bytes(b"private-serial\n")

    def check_report(self, status, *args, fields=""):
        result = subprocess.run([CLI, *args], text=True, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, 0 if status == "matched" else 1)
        self.assertEqual(result.stdout, f"source=linux-dmi status={status}{fields} mode=observation-only\n")
        self.assertEqual(result.stderr, "")

    def test_expect_checks_and_never_overrides(self):
        self.check_report("matched", self.dmi, fields=AIR)
        self.check_report("matched", "--expect", "MacBookAir7,2", self.dmi, fields=AIR)
        self.check_report("unexpected-model", self.dmi, "--expect", "MacBookPro8,1", fields=AIR)

    def test_missing(self):
        (self.dmi / "board_vendor").unlink()
        self.check_report("missing", self.dmi)

    def test_unknown_or_mismatched_board(self):
        for board in (b"private-board\n", b"Mac-9F18E312C5C2BF0B\n"):
            (self.dmi / "board_name").write_bytes(board)
            self.check_report("unsupported", "--expect", "MacBookAir7,2", self.dmi)

    def test_reject_trailing_data_and_overflow(self):
        for suffix in (b"\nprivate", b"\x00private", b"\n\n", b"\xff", b"x" * 256):
            with self.subTest(suffix=suffix):
                (self.dmi / "product_name").write_bytes(b"MacBookAir7,2" + suffix)
                self.check_report("malformed", self.dmi)

    def test_usage(self):
        for args in (("--expect",), ("--private",), (self.dmi,), ("--expect", "a", "--expect", "b")):
            with self.subTest(args=args):
                result = subprocess.run([CLI, self.dmi, *args], text=True, capture_output=True, timeout=5)
                self.assertEqual((result.returncode, result.stdout), (2, ""))
                self.assertTrue(result.stderr.startswith("Usage:"))
                self.assertNotIn("private", result.stderr)


if __name__ == "__main__":
    unittest.main()
