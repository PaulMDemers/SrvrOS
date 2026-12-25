import subprocess
import unittest

from pro112_chipword import receipt, compare, selector, check_port


def fixture(value):
    lines = subprocess.check_output(["build/tests/pro112-selector-fence", "normal"], text=True)
    for key, word in (("80", "18001000"), ("70", "18101000")):
        lines = lines.replace(f"w{key}=0x0000000000000000", f"w{key}=0x00000000{word}")
    lines = lines.splitlines()
    rows = [f"pro112-chipword: pass={i} bar0=3028 width=4 value=0x{value:016x} writes=0 attach=0"
            for i in range(2)]
    lines[7:7] = [selector.CHIP, *rows, selector.CLEAN]
    return "\n".join(lines).replace("loads=2", "loads=10")


class ChipWord(unittest.TestCase):
    def test_port(self):
        for device in (0x10000e, 0x11000e):
            state = {"device": hex(device)}
            port = {"before": state.copy(), "after": state.copy()}
            baseline = {"device_status": hex(device >> 16)}
            evidence = {"boundaries": {"00:1c.2": port}, "baseline": {"00:1c.2": baseline}}
            check_port(evidence)
            for row in port.values():
                row["device"] = hex(device ^ 0x10000)
                with self.assertRaises(ValueError):
                    check_port(evidence)
                row.update(state)
            baseline["device_status"] = hex((device >> 16) ^ 1)
            with self.assertRaises(ValueError):
                check_port(evidence)
            baseline["device_status"] = hex(device >> 16)
            for row in port.values():
                row["device"] = hex(device ^ 1)
            with self.assertRaises(ValueError):
                check_port(evidence)

    def test_comparison(self):
        for value in (0, 1, 0x12340000, 0xfffffffe):
            text = fixture(value)
            sample = receipt(text, True)
            self.assertEqual(sample, receipt("\n".join(text.splitlines()[:11]), False))
            result = compare(sample)
            self.assertEqual(result["ubuntu_runtime"]["match"], value == 0)
            self.assertEqual(result["synthetic"]["match"], value == 0x12340000)
            self.assertEqual(int(result["synthetic"]["xor"], 16), value ^ 0x12340000)

    def test_reject(self):
        text = fixture(0)
        for old, new in (("pass=0", "pass=1"), ("bar0=3028", "bar0=0028"), ("width=4", "width=2"),
                         ("loads=10", "loads=9"), ("value=0x0", "value=0x1"),
                         ("value=0x0000000000000000", "value=0x0000000000000001"),
                         ("18001000", "18002000"), ("1810a000", "18101000"), ("15034360", "15034361"),
                         ("writes=0", "writes=1"), ("frees=3", "frees=2"), ("ok=1", "ok=0")):
            with self.assertRaises(ValueError):
                receipt(text.replace(old, new, 1), True)
        for bad in (fixture(0xffffffff), fixture(0xdeadbeef), text + "\n" + text.splitlines()[8],
                    text.replace(text.splitlines()[9], ""), text.replace("18101000", "18100000")):
            with self.assertRaises(ValueError):
                receipt(bad, True)
