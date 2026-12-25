"""Exercise the private receipt contract using output from the host PCI fixture."""
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory
import unittest

import pro112_census as census


class CensusTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        repo = Path(__file__).resolve().parents[1]
        with TemporaryDirectory() as d:
            exe = Path(d) / "census"
            subprocess.run([*shlex.split(os.environ.get("HOST_CC", "cc")), "-std=c11",
                            "-Ikernel/include", "-Ishared/include", "tools/test_pro112_census.c",
                            "-o", exe], cwd=repo, check=True)
            lines = subprocess.check_output([exe, "--fixture"], text=True).splitlines()
        assert len(lines) == 69
        cls.boot = "\n".join(["pci: devices=23 config=ecam",
                              "pro112-wlan: baseline=complete attach=0 BAR_access=0",
                              *lines[:23], census.STATE, census.SAMPLED, *lines[23:46],
                              "xhci: firmware handoff=OS-owned", "irq: enabling interrupts",
                              "workspace-log: snapshot=boot.log monotonic_us=3000000 total_before=1"])
        cls.final = "\n".join([cls.boot, "hsw-sample-ref: v=1", *lines[46:],
                               "pro112-wlan: saving baseline and returning to Ubuntu",
                               "workspace-log: snapshot=exit.log monotonic_us=3500000 total_before=2"])
        cls.passes = [dict(begin=b, end=b + 50000, target_reads=27, retirement_verified=True,
                           claim_released=True) for b in (150000, 240000)]
        cls.baseline = {"00:1c.2": dict(command="0x7", msi_enabled=False),
                        "02:00.0": dict(command="0x6", msi_enabled=False)}

    def test_observation_only(self):
        data = census.decode(self.boot, self.final, self.passes, self.baseline)
        last = data["phases"][-1]
        self.assertEqual(len(last["masters"]), 22)
        self.assertEqual(last["pending_seen"], ["0000:00:14.0"])
        self.assertEqual(last["message_enabled"], ["0000:00:14.0", "0000:07:00.0"])
        self.assertEqual(last["changed_since_first"], last["message_enabled"])
        self.assertFalse(any(v for k, v in data.items() if k != "phases"))

    def test_malformed_or_out_of_order(self):
        for before, after in [
            ("phase=1", "phase=2"), ("peers=22", "peers=21"), ("writes=0", "writes=1"),
            ("begin=350001", "begin=270000"), ("end=3400046", "end=3600000"),
            ("rid=0 ", "rid=8 "), ("id=218398854", "id=0"), ("pin=3", "pin=1"),
            ("buses=131584", "buses=197376"), ("msi=1 msix=1", "msi=2 msix=2"),
            ("pending=1,1", "pending=0,1"), ("command=7", "command=3"),
            ("line=0", "line=256"), ("hsw-sample-ref:", "other:"),
            (census.SAMPLED, census.SAMPLED + "\npro112-census: refused phase=1"),
            ("irq: enabling interrupts", ""), ("xhci: firmware handoff=OS-owned", "")]:
            with self.subTest(before=before):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    census.decode(self.boot.replace(before, after), self.final.replace(before, after),
                                  self.passes, self.baseline)

    def test_mismatch_or_unretired(self):
        with self.assertRaises(ValueError):
            census.decode(self.boot.replace("line=0", "line=3"), self.final, self.passes, self.baseline)
        with self.assertRaises(ValueError):
            census.decode(self.boot, self.final, [self.passes[0], dict(self.passes[1], claim_released=False)],
                          self.baseline)
