import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class RehearsalTests(unittest.TestCase):
    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-rehearse-adapter",
                                        "opregion", str(fault)], text=True)

    def test_profile(self):
        version = "ram-usb-v15-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-bcs=disable-idle-once srvros.hsw-bind=rehearse-one", config)
        self.assertEqual(config.replace(" srvros.hsw-bind=rehearse-one", ""),
                         boot.limine_config("a"*16, version.replace("v15-", "v14-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_rehearse=True)

    def test_handback(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertEqual(result["ggtt_writes"], 2112)
        self.assertTrue(result["binding"]["retained_until_reset"])
        self.assertFalse(result["ownership"] or result["binding"]["translation_retirement_proven"])
        for before, after in (("released=2", "released=3"), ("restored=1056", "restored=1055"),
                              ("pa=268435456 bound=", "pa=276824064 bound="),
                              ("invalidations=2", "invalidations=1"), ("checked=1", "checked=0"),
                              ("ggtt_writes=2112", "ggtt_writes=0"), ("retired=11", "retired=10")):
            self.assertIn(before, text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before, after))

    def test_failures(self):
        for fault in range(1, 8):
            text = self.capture(fault)
            self.assertNotIn("completed=yes", text)
            self.assertIn("checked=0", text)
            if fault == 7:
                self.assertIn("attempts=0", text)
            else:
                self.assertIn("retired=0 uncertain=1 writes=1", text)
