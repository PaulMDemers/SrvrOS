import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class ParkTests(unittest.TestCase):
    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-park-adapter",
                                        "opregion", str(fault)], text=True)

    def test_profile(self):
        version = "ram-usb-v14-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-wake=kernel-bit-once srvros.hsw-bcs=disable-idle-once", config)
        self.assertEqual(config.replace(" srvros.hsw-bcs=disable-idle-once", ""),
                         boot.limine_config("a"*16, version.replace("v14-", "v13-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_park_once=True)

    def test_handback(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertEqual(result["bcs_writes"], 1)
        self.assertFalse(result["parking"]["dma_retired"] or result["ownership"])
        for before, after in (("attempts=1 verified=2", "attempts=2 verified=2"),
                              ("control=61440", "control=61441"), ("fifo=32", "fifo=20"),
                              ("mode=512", "mode=0"), ("released=1", "released=0"),
                              ("hsw-park:", "missing:"), ("retired=8", "retired=7")):
            self.assertIn(before, text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before, after))

    def test_refusals(self):
        for fault in range(1, 10):
            text = self.capture(fault)
            self.assertIn("attempts=1 verified=0" if fault in (5, 9) else "attempts=0 verified=0", text)
            self.assertNotIn("completed=yes", text)
            if fault in (5, 9):
                self.assertIn("retired=0 uncertain=1 writes=1", text)
