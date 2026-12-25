import unittest

from pro112_boardid import receipt, PROFILE
from test_pro112_ccinfo import fixture


class BoardIdentity(unittest.TestCase):
    def test_replay(self):
        row = ("pro112-boardid: ok=1 guards=4 words=10 rev0=0x0000000000007a01 "
               "rev1=0x0000000000007a01 writes=0 attach=0")
        lines = fixture(PROFILE, 12).splitlines()
        lines[10] = lines[10].replace("loads=12", "loads=26")
        lines.insert(10, row)
        text = "\n".join(lines)
        self.assertEqual(receipt(text, True), receipt("\n".join(lines[:12]), False))
        self.assertEqual(receipt(text, True)["revision"], "0x7a01")
        for a, b, n in [(row, "", 1), (row, row+"\n"+row, 1), ("7a01", "7a00", 1),
                        ("7a01", "ffff", 2), ("7a01", "0000", 2), ("ok=1", "ok=0", 1),
                        ("guards=4", "guards=3", 1), ("words=10", "words=11", 1),
                        ("loads=26", "loads=25", 1), ("58680001", "58680002", 2),
                        ("attach=0", "attach=1", -1), ("frees=3", "frees=2", 1)]:
            with self.subTest(a=a, b=b), self.assertRaises(ValueError):
                receipt(text.replace(a, b, n), True)
