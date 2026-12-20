import subprocess
import unittest

from pro112_selector import receipt, CHIP, CLEAN, FIELDS


class Selector(unittest.TestCase):
    def test_replay(self):
        lines = subprocess.check_output(["build/tests/pro112-selector-fence", "normal"],
                                        text=True).splitlines()
        lines[7:7] = [CHIP, CLEAN]
        final = "\n".join(lines)
        self.assertEqual(receipt(final, True), receipt("\n".join(lines[:9]), False))
        for key in FIELDS:
            before = f"w{key}=0x0000000000000000"
            after = f"w{key}=0x0000000018001000"
            self.assertEqual(receipt(final.replace(before, after), True)[key], "0x18001000")
            with self.assertRaises(ValueError):
                receipt(final.replace(before, after, 1), True)
        for src, dst in [(CHIP, ""), (CHIP, CHIP + "\n" + CHIP), ("15034360", "15034361"),
                         ("1810a000", "18102000"), ("fixed=12288", "fixed=0"),
                         ("writes=0", "writes=1"), ("loads=2", "loads=1"), ("stable=1", "stable=0"),
                         ("frees=3", "frees=2"), ("phase=3", "phase=1"), ("invlpg=1040", "invlpg=520"),
                         ("w80=0x0000000000000000", "w80=0x0000000000000001"),
                         ("w70=0x0000000000000000", "w70=0x00000000ffffffff")]:
            with self.subTest(src=src), self.assertRaises(ValueError):
                receipt(final.replace(src, dst), True)
