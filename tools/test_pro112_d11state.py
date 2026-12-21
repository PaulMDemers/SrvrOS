import unittest

from pro112_d11state import HEADER, PROFILE, receipt
from test_pro112_ccinfo import fixture


def sample(reset=0, status=0x1000):
    lines = fixture(PROFILE, 12).splitlines()
    lines[10] = lines[10].replace("loads=12", "loads=20")
    lines[10:10] = [HEADER] + [
        f"pro112-d11state-data: pass={i} before=0x0000000000000000 control=0x{reset:016x} "
        f"iost=0x{status:016x} after=0x0000000000000000" for i in range(2)]
    return "\n".join(lines)


class Wrapper(unittest.TestCase):
    def test_states(self):
        text = sample()
        r = receipt(text, True)
        self.assertEqual(r, receipt("\n".join(text.splitlines()[:14]), False))
        self.assertTrue(r["dma64_bit"])
        self.assertFalse(r["reset_asserted"])
        self.assertTrue(receipt(sample(1, 0), True)["reset_asserted"])
        self.assertTrue(receipt(sample(0, 0), True)["all_zero"])
        self.assertTrue(receipt(sample(1, 0x4000), True)["bist_error"])
        for pair in [(2, 0), (1, 0xdead), (0, 0xffff), (1, 0x10000), (0, 0xffffffff)]:
            with self.assertRaises(ValueError):
                receipt(sample(*pair), True)

    def test_rejections(self):
        text = sample()
        for field in ["before=", "after=", "control=", "iost=", "loads=20", "pass=1",
                      "loads=8", "removed=1", "frees=3", "w70=", "w80=", "ok=1"]:
            bad = text.replace(field, field+"1", 1)
            self.assertNotEqual(text, bad)
            with self.assertRaises(ValueError):
                receipt(bad, True)
        for bad in (text.replace("1000 after", "1001 after", 1), text+"\n"+HEADER,
                    text+"\npro112-switch: writes=2", text.replace(HEADER, "")):
            with self.assertRaises(ValueError):
                receipt(bad, True)
