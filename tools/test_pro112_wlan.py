"""Replay output from the native sampler linked to synthetic host PCI and VMM."""
from pathlib import Path
import subprocess
import unittest

from pro112_wlan import verify

HOST = Path(__file__).resolve().parents[1] / "build/tests/pro112-wlan"


@unittest.skipUnless(HOST.exists(), "make test-pro112-wlan")
class Replay(unittest.TestCase):
    def setUp(self):
        raw = subprocess.check_output([HOST, "emit"], text=True)
        boot = ("pro112-ecam: state=3 adopted=1 invalidations=39936 vt_d_reads=0 gpu_writes=0\n" +
                raw + "pro112-wlan: baseline=complete attach=0 BAR_access=0\n")
        final = boot + "pro112-wlan: saving baseline and returning to Ubuntu\nretina-trial: desktop returned=0\n"
        self.boot, self.final = boot, final

    def test_continuity(self):
        boot, final = self.boot, self.final
        result = verify(boot, final, pci_pair=True)
        self.assertEqual(result["02:00.0"]["status"], "0x810")
        self.assertEqual(result["pci_pair"]["0x88"]["srvros"], "0x00000000")
        self.assertEqual(result["pci_pair"]["0xd4"]["srvros"], "0x00000400")
        self.assertTrue(all(v["match"] for v in result["pci_pair"].values()))
        with self.assertRaises(ValueError):
            verify(boot, boot, pci_pair=True)
        for old, new in [("absent=1", "absent=0"), ("0134106b", "0117106b"),
                         ("outside_ram=1", "outside_ram=0"), ("pass=2", "pass=1"),
                         ("0x0000000008100006", "0x0000000008100002")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                verify(boot.replace(old, new, 1), final.replace(old, new, 1), pci_pair=True)

    def test_pair_difference_and_refusals(self):
        d4 = "offset=0x00000000000000d4 value=0x0000000000000400"
        zero = d4[:-3] + "000"
        logs = self.boot, self.final
        result = verify(*(s.replace(d4, zero) for s in logs), pci_pair=True)["pci_pair"]
        self.assertEqual(result["0xd4"]["xor"], "0x00000400")
        self.assertFalse(result["0xd4"]["match"])
        self.assertTrue(result["0x88"]["match"])
        for bad in [lambda s: s.replace(d4, zero, 1), lambda s: s.replace(d4, zero, 2),
                    lambda s: s.replace(d4, d4[:-8] + "ffffffff"),
                    lambda s: s.replace("0044ac09", "0010ac09"),
                    lambda s: s.replace("00020010", "00010010"),
                    lambda s: s.replace("000000d4 value=", "00000088 value="),
                    lambda s: s.replace("attach=0", "attach=1"),
                    lambda s: s.replace("returned=0", "returned=01")]:
            with self.assertRaises(ValueError):
                verify(*(bad(s) for s in logs), pci_pair=True)
        with self.assertRaises(ValueError):
            verify(self.boot, self.final.replace(d4, zero), pci_pair=True)

    def test_legacy_has_no_pair(self):
        def legacy(text):
            lines = text.splitlines()
            for pos in reversed([i for i, line in enumerate(lines) if "00000110 value=" in line]):
                del lines[pos+1:pos+6]
            return "\n".join(lines)
        logs = legacy(self.boot), legacy(self.final)
        self.assertNotIn("pci_pair", verify(*logs))
        with self.assertRaises(ValueError):
            verify(*logs, pci_pair=True)

    def test_aer_boundaries(self):
        from pro112_aer import compare
        for changed in ("0", "1"):
            raw = subprocess.check_output([HOST, "aer", changed], text=True)
            result = compare(raw, raw)
            for state in result.values():
                self.assertEqual(state["changed"], ["ue"] if changed == "1" else [])
            for bad in (raw.replace("after=1", "after=0"), raw.replace("writes=0", "writes=1"),
                        raw + raw, raw.replace("extended=1", "extended=0")):
                with self.assertRaises(ValueError):
                    compare(bad, bad)
            with self.assertRaises(ValueError):
                compare(raw, "")
