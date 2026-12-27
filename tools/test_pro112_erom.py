import subprocess
import unittest

from pro112_d11_dma import check_client_window
from pro112_erom import check_profile, decode, receipt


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

    def test_default_responder(self):
        # Synthesize the ARM default component including the wide final size.
        default = [0x43bfff01, 0x80201, 0xa0025, 0xe8035, 0x7f18000,
                   0x10000035, 0x8000000, 0x18006035, 0xf9000, 0x1810c035, 0xf3000,
                   0x18300035, 0x100000, 0x18800035, 0x3800000, 0x1d000035,
                   0xe3000008, 0x7fffffff, 0x1810b085]
        prefix = self.words[:-1]
        layout = decode(prefix + default + [15])
        self.assertEqual(len(layout["cores"]), 5)
        self.assertEqual(layout["components"][-1]["regions"][-2]["size"], 0x7fffffffe3000000)
        with self.assertRaises(ValueError):
            check_profile(layout)
        for i, value in ((0, 0x4bffff01), (0, 0x43bffe01), (1, 0x201), (2, 0xa0005),
                         (17, 0), (18, 0x18101085), (18, 0x1810b185)):
            with self.subTest(i=i), self.assertRaises(ValueError):
                decode(prefix + default[:i] + [value] + default[i+1:] + [15])
        with self.assertRaises(ValueError):
            decode(prefix + default*2 + [15])

    def test_dma64_window(self):
        sample = dict(dma64_bit=True, iost="0x1008",
                      ccinfo={"windows": {"70": "0x18101000", "80": "0x18001000"}})
        # Insert the extended slave address between the low Gen2 aperture
        # and its wrapper in the small synthetic ROM.
        window = [0x13d, 0x80000000, 8, 0x80000000]

        def check(region, observed=sample):
            layout = decode(self.words[:16] + region + self.words[16:])
            check_client_window(layout, observed)

        check(window)
        for bad in ([], window*2, [0x3d, *window[1:]], [0x13d, 0x70000000, *window[2:]],
                    [*window[:3], 0x40000000], [0x13d, 0x80000000, 0x1000]):
            with self.subTest(region=bad), self.assertRaises(ValueError):
                check(bad)
        for bad in ({"dma64_bit": False}, {"iost": "0x8"},
                    {"ccinfo": {"windows": {"70": "0x18103000", "80": "0x18001000"}}}):
            with self.subTest(sample=bad), self.assertRaises(ValueError):
                check(window, {**sample, **bad})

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
