import unittest

from pro112_barmap import DONE, receipt


class Mapping(unittest.TestCase):
    def test_receipt(self):
        start = "pro112-fence: writes=1 polls=1 held=1 attach=0\n"
        end = "\npro112-fence-state: phase=3"
        receipt(start + DONE)
        receipt(start + DONE + end)
        for text in (start, DONE + "\n" + start, start + end + "\n" + DONE,
                     start + DONE + "\n" + DONE):
            with self.assertRaises(ValueError):
                receipt(text)
        for field in DONE.split()[1:]:
            with self.subTest(field=field), self.assertRaises(ValueError):
                receipt(start + DONE.replace(field, field.split("=")[0] + "=9"))
