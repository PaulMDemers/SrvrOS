import struct
import unittest
from unittest.mock import patch

from pro112_owner import chipcommon, erom_image, return_words, pi_image, srom_control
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

    def test_srom_control(self):
        info = receipt(clock(), True)["ccinfo"]
        self.assertEqual(srom_control(info), bytes.fromhex("23 00 00 00"))
        self.assertEqual(srom_control(receipt("\n".join(clock().splitlines()[:16]), False)["ccinfo"]),
                         srom_control(info))

    def test_srom_refusals(self):
        info = receipt(clock(), True)["ccinfo"]
        for change in (dict(srom="0x22"), dict(srom="0x80000023"), dict(srom=None),
                       dict(cap="0x18680001"), dict(passes=1), dict(loads=10),
                       dict(writes=1), dict(board_reads=1), dict(attach=True)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                srom_control({**info, **change})

    def test_pi_capture(self):
        pi = dict(page="0x18003000", offset="0x800", word="0x3801", index=3, matches_model=True,
                  loads=2, mmio_writes=0, selector_writes=2, restored=True, attach=False)
        fence = dict(held_until_exit_check=True, attach=False)
        with patch("pro112_owner.pro112_pciepi.verify", return_value=dict(pciepi=pi, fence=fence)):
            self.assertEqual(pi_image(None), bytes.fromhex("01 38"))
        for change in (dict(page="0x18103000"), dict(offset="0x802"), dict(word="0x3800"),
                       dict(word="0x2801"), dict(index=2), dict(matches_model=False), dict(loads=1),
                       dict(mmio_writes=1), dict(selector_writes=1), dict(restored=False), dict(attach=True)):
            with self.subTest(change=change), patch("pro112_owner.pro112_pciepi.verify",
                    return_value=dict(pciepi={**pi, **change}, fence=fence)), self.assertRaises(ValueError):
                pi_image(None)
        for change in (dict(held_until_exit_check=False), dict(attach=True)):
            with self.subTest(change=change), patch("pro112_owner.pro112_pciepi.verify",
                    return_value=dict(pciepi=pi, fence={**fence, **change})), self.assertRaises(ValueError):
                pi_image(None)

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
