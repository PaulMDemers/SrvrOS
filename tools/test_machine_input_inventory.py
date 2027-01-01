from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


TOOL = Path(__file__).with_name("machine_input_inventory.py")


class InputInventoryTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.usb = self.root / "devices"
        self.usb.mkdir()
        self.pci = self.root / "0000:00:14.0"
        self.bus = self.pci / "usb1"
        self.bus.mkdir(parents=True)
        (self.pci / "class").write_text("0x0c0330\n")
        for name in ("sys_vendor", "board_vendor"):
            (self.root / name).write_text("Apple Inc.\n")
        self.machine("MacBookAir7,2", "Mac-937CB26E2E02BB01")

    def machine(self, model, board):
        (self.root / "product_name").write_text(model + "\n")
        (self.root / "board_name").write_text(board + "\n")

    def device(self, name, product, vendor="05ac", parent=None):
        path = (parent or self.bus) / name
        path.mkdir()
        (path / "idVendor").write_text(vendor + "\n")
        (path / "idProduct").write_text(product + "\n")
        (path / "serial").write_text("private-serial\n")
        (self.usb / name).symlink_to(path)
        return path

    def check_report(self, status, *args):
        result = subprocess.run([sys.executable, TOOL, "--dmi-root", self.root,
                                 "--usb-root", self.usb, *args],
                                text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0 if status == "matched" else 1)
        self.assertEqual(result.stderr, "")
        self.assertNotIn("private", result.stdout)
        self.assertNotIn("dead", result.stdout)
        lines = result.stdout.splitlines()
        if status == "unexpected-model":
            self.assertEqual(len(lines), 1)
            self.assertIn("status=unexpected-model ", lines[0])
        else:
            self.assertEqual(len(lines), 2)
            self.assertIn("source=linux-dmi status=matched ", lines[0])
            self.assertEqual(lines[1], f"source=linux-usb status={status} mode=observation-only")

    def test_direct_xhci_ignores_interfaces_and_other_products(self):
        self.device("1-2", "dead")
        topcase = self.device("1-3", "0291")
        (self.usb / "1-3:1.0").symlink_to(topcase)
        self.check_report("matched", "--expect", "MacBookAir7,2")
        self.check_report("unexpected-model", "--expect", "MacBookPro8,1")

    def test_ehci_behind_hub(self):
        self.machine("MacBookPro8,1", "Mac-94245B3640C91C81")
        (self.pci / "class").write_text("0x0c0320\n")
        hub = self.device("1-1", "2513", "0424")
        self.device("1-1.2", "0245", parent=hub)
        self.check_report("matched")

    def test_wrong_vendor_or_product_and_duplicate(self):
        self.device("1-1", "0291", "dead")
        self.device("1-2", "0290")
        self.check_report("missing")
        self.device("1-3", "0291")
        self.device("1-4", "0291")
        self.check_report("ambiguous")

    def test_controller_must_be_identifiable_and_expected(self):
        self.device("1-3", "0291")
        (self.pci / "class").write_text("0x0c0320\n")
        self.check_report("controller-mismatch")
        (self.pci / "class").unlink()
        self.check_report("controller-unknown")

    def test_unreadable_or_malformed_identity_prevents_unique_match(self):
        self.device("1-3", "0291")
        bad = self.device("1-4", "0291\nprivate")
        self.check_report("incomplete")
        (bad / "idProduct").unlink()
        self.check_report("incomplete")


if __name__ == "__main__":
    unittest.main()
