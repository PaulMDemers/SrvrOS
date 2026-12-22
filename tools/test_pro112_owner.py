import struct
import unittest

from pro112_owner import chipcommon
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
