import subprocess
import unittest

from pro112_erom import decode, receipt


class Inventory(unittest.TestCase):
    def setUp(self):
        self.final = subprocess.check_output(["build/tests/pro112-erom", "log"], text=True)
        self.boot = self.final.split("pro112-fence-state: phase=3")[0]
        self.words = receipt(self.boot, self.final)

    def test_layout(self):
        self.assertEqual(decode(self.words)["cores"]["0x812"]["revision"], 42)
        # Upper address and size payloads are not tags, even if they look like one.
        extended = self.words[:14] + [0x13d, 15, 0x1008, 1] + self.words[16:]
        region = decode(extended)["components"][2]["regions"][1]
        self.assertEqual((region["base"], region["size"]), (15 << 32, (1 << 32)+4096))

    def test_rejections(self):
        for end in range(len(self.words)):
            with self.assertRaises(ValueError):
                decode(self.words[:end])
        for i, value in ((0, 0x43b80001), (1, 0), (2, 15), (4, 0x1810a0c5),
                         (5, 0x4bf80001), (6, 0x29004211), (9, 0x181000c5),
                         (10, 0x4bf82001), (15, 0), (18, 0x03004211), (20, 0x18000005),
                         (23, 0xffffffff), (25, 0x18004015), (26, 0x181041c5)):
            with self.subTest(i=i), self.assertRaises(ValueError):
                decode(self.words[:i] + [value] + self.words[i+1:])
        for words in (self.words+[15], self.words[:17]+[15], [3]*256+[15]):
            with self.assertRaises(ValueError):
                decode(words)

    def test_receipts(self):
        for old, new in (("loads=58", "loads=57"), ("words=28", "words=29"), ("match=1", "match=0"),
                         ("index=4 ", "index=8 "), ("1810a000", "18001000"), ("writes=2", "writes=1"),
                         ("frees=3", "frees=2"), ("held=1", "held=0"), ("attach=0", "attach=1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                receipt(self.boot.replace(old, new), self.final.replace(old, new))
        with self.assertRaises(ValueError):
            receipt(self.boot, self.final.replace("4bf80001", "4bf81001"))
