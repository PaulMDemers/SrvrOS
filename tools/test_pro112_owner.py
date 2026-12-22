import struct
import unittest
from unittest.mock import patch

from pro112_owner import chipcommon, erom_image, return_words
from pro112_d11clock import receipt
from test_pro112_d11clock import clock


class OwnerInputs(unittest.TestCase):
    def test_chipcommon(self):
        final = clock()
        boot = "\n".join(final.splitlines()[:16])
        self.assertEqual(struct.unpack("<II", chipcommon(boot, final)), (0x15034360, 0x1810a000))

    def test_chipcommon_refusals(self):
        text = clock()
        row = next(s for s in text.splitlines() if s.startswith("pro112-cc:"))
        for bad in ("", row + "\n" + row, row.replace("fixed=12288", "fixed=0"),
                    row.replace("15034360", "15034361"), row.replace("1810a000", "1810b000"),
                    row.replace("writes=0", "writes=1"), row.replace("loads=12", "loads=2")):
            changed = text.replace(row, bad)
            for pair in ((text, changed), (changed, text), (changed, changed)):
                with self.subTest(row=bad), self.assertRaises(ValueError):
                    chipcommon(*pair)

    def test_return_order(self):
        info = receipt(clock(), True)["ccinfo"]
        self.assertEqual(struct.unpack("<4I", return_words(info)), (0xa4d, 0x58680001, 3, 0x10a22b11))

    def test_return_refusals(self):
        info = receipt(clock(), True)["ccinfo"]
        for k in ("status", "cap", "ext", "pmu"):
            for value in (None, hex(int(info[k], 16) ^ 1)):
                with self.subTest(key=k, value=value), self.assertRaises(ValueError):
                    return_words({**info, k: value})
        for change in (dict(windows={"70": "0x18100000"}), dict(writes=1), dict(attach=True),
                       dict(passes=1), dict(board_reads=1)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                return_words({**info, **change})

    def test_erom_refusals(self):
        evidence = dict(erom=dict(passes=2), winswitch=dict(saved="0x18001000", restored="0x18001000"),
                        fence=dict(held_until_exit_check=True, attach=False))
        for change, count in (({}, 75), ({}, 77), ({}, 76), (dict(erom=dict(passes=1)), 76),
                              (dict(winswitch=dict(saved="0x18001000", restored="0x1810a000")), 76),
                              (dict(fence=dict(held_until_exit_check=False, attach=False)), 76),
                              (dict(fence=dict(held_until_exit_check=True, attach=True)), 76)):
            with self.subTest(change=change, count=count), patch(
                    "pro112_owner.pro112_erom.verified_capture",
                    return_value=(dict(evidence, **change), [0]*count)):
                reason = "contents changed" if count == 76 and not change else "unexpected EROM evidence"
                with self.assertRaisesRegex(ValueError, reason):
                    erom_image(None)
