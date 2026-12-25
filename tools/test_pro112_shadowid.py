import unittest

import pro112_boardid
from pro112_shadowid import HEADER, PROFILE, receipt
from test_pro112_ccinfo import fixture


def sample():
    lines = fixture(PROFILE, 12).splitlines()
    lines[10] = lines[10].replace("loads=12", "loads=26")
    lines[10:10] = [HEADER] + [
        f"pro112-shadowid-data: pass={i} product=0x0000000000000112 vendor=0x000000000000106b "
        "revision=0x0000000000002420" for i in range(2)]
    return "\n".join(lines)


class Observation(unittest.TestCase):
    def test_separate(self):
        text = sample()
        r = receipt(text, True)
        self.assertEqual(r, receipt("\n".join(text.splitlines()[:14]), False))
        self.assertEqual(r["pci_subsystem"], "106b:0134")
        self.assertEqual(r["revision"], "0x2420")
        self.assertTrue(r["ids_populated"])
        self.assertFalse(r["crc_verified"])
        self.assertEqual(r["shadow_subsystem"], "106b:0112")
        self.assertFalse(r["matches_pci"] or r["attach"])
        self.assertTrue(receipt(text.replace("0112", "0134"), True)["matches_pci"])
        self.assertFalse(receipt(text.replace("0112", "ffff"), True)["ids_populated"])
        with self.assertRaises(ValueError):
            pro112_boardid.receipt(text, True)

    def test_reject(self):
        text = sample()
        for x, y, n in [("0112", "0134", 1), ("106b", "0000", 1), ("2420", "ffff", 2),
                        ("2420", "2421", 1), ("guards=4", "guards=3", 1), ("attach=0", "attach=1", -1),
                        ("58680001", "58680002", -1), ("loads=26", "loads=24", 1),
                        ("frees=3", "frees=2", 1), (HEADER, HEADER+"\n"+HEADER, 1)]:
            with self.subTest(x=x), self.assertRaises(ValueError):
                receipt(text.replace(x, y, n), True)
