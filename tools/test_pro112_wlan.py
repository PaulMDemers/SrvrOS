"""Replay output from the native sampler linked to synthetic host PCI and VMM."""
from pathlib import Path
import subprocess
import unittest

from pro112_wlan import verify

HOST = Path(__file__).resolve().parents[1] / "build/tests/pro112-wlan"


@unittest.skipUnless(HOST.exists(), "make test-pro112-wlan")
class Replay(unittest.TestCase):
    def test_continuity(self):
        raw = subprocess.check_output([HOST, "emit"], text=True)
        boot = ("pro112-ecam: state=3 adopted=1 invalidations=1 vt_d_reads=0 gpu_writes=0\n" +
                raw + "pro112-wlan: baseline=complete attach=0 BAR_access=0\n")
        final = boot + "pro112-wlan: saving baseline and returning to Ubuntu\nretina-trial: desktop returned=0\n"
        self.assertEqual(verify(boot, final)["02:00.0"]["status"], "0x810")
        with self.assertRaises(ValueError):
            verify(boot, boot)
        for old, new in [("absent=1", "absent=0"), ("0134106b", "0117106b"),
                         ("outside_ram=1", "outside_ram=0"), ("pass=2", "pass=1"),
                         ("0x0000000008100006", "0x0000000008100002")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                verify(boot.replace(old, new, 1), final.replace(old, new, 1))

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
