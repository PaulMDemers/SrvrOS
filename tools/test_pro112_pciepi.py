import subprocess
import unittest
from pro112_pciepi import receipt


def capture(case):
    text = subprocess.check_output(["build/tests/pro112-pciepi", case], text=True)
    return "\n".join(text.splitlines()[:-3]), text


class ShadowIndex(unittest.TestCase):
    def test_values(self):
        for case, index in [("normal", 3), ("wrong", 2)]:
            sample = receipt(*capture(case))
            self.assertEqual(sample["index"], index)
            self.assertEqual(sample["matches_model"], index == 3)
            self.assertFalse(sample["attach"] or sample["mmio_writes"])

    def test_native_word(self):
        boot, final = capture("normal")
        result = receipt(boot.replace("3456", "3801"), final.replace("3456", "3801"))
        self.assertEqual(result["word"], "0x3801")
        self.assertEqual(result["index"], 3)
        self.assertTrue(result["matches_model"] and result["restored"])

    def test_reject(self):
        boot, final = capture("normal")
        with self.assertRaises(ValueError):
            receipt(boot, capture("wrong")[1])
        for x, y in [("3456", "ffff"), ("b=0x0000000000003456", "b=0x0000000000003457"),
                     ("width=2", "width=4"), ("offset=2048", "offset=2050"), ("match=1", "match=0"),
                     ("18003000", "1810a000"), ("writes=2", "writes=1"), ("loads=4", "loads=5"),
                     ("restore_ok=1", "restore_ok=0"), ("frees=3", "frees=2"), ("attach=0", "attach=1"),
                     ("writes=0", "writes=1"), ("switch-end:", "missing:"), ("0402", "0406")]:
            with self.subTest(x=x), self.assertRaises(ValueError):
                receipt(boot.replace(x,y), final.replace(x,y))
