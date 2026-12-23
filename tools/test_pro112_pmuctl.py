import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import pro112_chipword
import pro112_pmuctl
from test_pro112_chipword import fixture as chipword


def fixture(value):
    return chipword(value).replace("pro112-chipword:", "pro112-pmuctl:").replace(
        "bar0=3028 width=4", "bar0=3600 width=4 cap=58680001 ext=3 pmucap=10a22b11").replace(
        "loads=10", "loads=16")


class PmuControl(unittest.TestCase):
    def test_guarded_pair(self):
        for value in (0, 1, 0x200, 0x400, 0x600, 0x12340000, 0xfffffffe):
            pair = pro112_pmuctl.receipt(fixture(value), True)
            self.assertEqual(int(pair["value"], 16), value)
            self.assertEqual(pair["no_ilp_on_wait"], bool(value & 0x200))
            self.assertEqual(pair["pll_update"], bool(value & 0x400))
            self.assertEqual((pair["loads"], pair["mmio_writes"], pair["selector_writes"]), (16, 0, 0))
            self.assertFalse(pair["attach"])

    def test_wrong_profile(self):
        text = fixture(0)
        for old, new in (("pass=0", "pass=1"), ("bar0=3600", "bar0=3604"), ("bar0=3600", "bar0=0600"),
                         ("cap=58680001", "cap=48680001"), ("ext=3", "ext=43"),
                         ("pmucap=10a22b11", "pmucap=10a22b10"), ("width=4", "width=2"),
                         ("value=0x0000000000000000", "value=0x0000000000000200"),
                         ("loads=16", "loads=10"), ("frees=3", "frees=2"), ("writes=0", "writes=1"),
                         ("18001000", "18000000"), ("1810a000", "18101000"), ("15034360", "15034361")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                pro112_pmuctl.receipt(text.replace(old, new, 1), True)
        for bad in (chipword(0), fixture(0xffffffff), fixture(0xdeadbeef),
                    text + "\n" + text.splitlines()[8], text + "\n" + chipword(0).splitlines()[8]):
            with self.assertRaises(ValueError):
                pro112_pmuctl.receipt(bad, True)
        with self.assertRaises(ValueError):
            pro112_chipword.receipt(text, True)

    def test_cross_snapshot_change(self):
        state = dict(device="0x10000e")
        evidence = {"boundaries": {"00:1c.2": dict(before=state, after=state)},
                    "baseline": {"00:1c.2": dict(device_status="0x10")}}
        with tempfile.TemporaryDirectory() as folder, patch.object(
                pro112_pmuctl.pro112_fence, "verify", return_value=evidence):
            root = Path(folder)
            (root / "boot.log").write_text("\n".join(fixture(0).splitlines()[:11]))
            (root / "exit.log").write_text(fixture(0))
            self.assertEqual(pro112_pmuctl.verify(root)["pmuctl"]["value"], "0x00000000")
            (root / "exit.log").write_text(fixture(0x200))
            with self.assertRaisesRegex(ValueError, "exit mismatch"):
                pro112_pmuctl.verify(root)
