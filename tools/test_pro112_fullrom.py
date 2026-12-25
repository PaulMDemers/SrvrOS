import unittest

from pro112_fullrom import HEADER, PROFILE, receipt
from test_pro112_ccinfo import fixture


class FullShadow(unittest.TestCase):
    def test_receipt(self):
        lines = fixture(PROFILE, 12).splitlines()
        lines[10] = lines[10].replace("loads=12", "loads=484")
        lines.insert(10, HEADER)
        text = "\n".join(lines)
        sample = receipt(text, True)
        self.assertTrue(sample["crc_verified"])
        self.assertEqual(sample, receipt("\n".join(lines[:12]), False))
        for field in HEADER.split()[1:] + ["loads=484", "frees=3", "removed=1"]:
            damaged = text.replace(field, field+"9")
            self.assertNotEqual(text, damaged)
            with self.assertRaises(ValueError):
                receipt(damaged, True)
        for extra in (HEADER, "pro112-shadowid:", "pro112-boardid:"):
            with self.assertRaises(ValueError):
                receipt(text+"\n"+extra, True)
