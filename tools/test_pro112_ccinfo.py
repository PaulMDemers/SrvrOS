import subprocess
import unittest

from pro112_ccinfo import receipt, FIELDS, selector


def fixture(values, count):
    lines = subprocess.check_output(["build/tests/pro112-selector-fence", "normal"], text=True)
    for key, value in (("80", "18001000"), ("70", "18101000")):
        lines = lines.replace(f"w{key}=0x0000000000000000", f"w{key}=0x00000000{value}")
    lines = lines.splitlines()
    rows = [f"pro112-ccinfo: pass={i}" + "".join(f" {k}=0x{v:016x}" for k, v in zip(FIELDS, values))
            + " writes=0 board_reads=0" for i in range(2)]
    lines[7:7] = [selector.CHIP, *rows, selector.CLEAN]
    return "\n".join(lines).replace("loads=2", f"loads={count}")


class ChipCommon(unittest.TestCase):
    def test_gates(self):
        for cap, ext, pmu, srom, count in [(1, 0, 0, 0, 8), (0x10000000, 64, 0, 0, 8),
                (0x10000000, 0, 2, 0, 10), (0x40000000, 0, 0, 3, 10), (0x50000000, 0, 2, 3, 12)]:
            text = fixture([cap, 0, ext, pmu, srom], count)
            self.assertEqual(receipt(text, True), receipt("\n".join(text.splitlines()[:11]), False))

    def test_invalid(self):
        text = fixture([0x50000000, 1, 0, 2, 3], 12)
        for before, after in [("pass=0", "pass=1"), ("board_reads=0", "board_reads=1"),
                              ("loads=12", "loads=10"), ("18001000", "18002000"),
                              ("frees=3", "frees=2"), ("status=0x0000000000000001", "status=0x0000000000000002")]:
            with self.assertRaises(ValueError):
                receipt(text.replace(before, after, 1), True)
        for cap, srom in [(0, 0), (0xffffffff, 0), (1, 2), (0x50000000, 0x80000001)]:
            with self.assertRaises(ValueError):
                receipt(fixture([cap, 1, 0, 2, srom], 12), True)
