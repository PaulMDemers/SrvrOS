import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class FlipTests(unittest.TestCase):
    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-flip-adapter",
                                        "opregion", str(fault)], text=True)

    def test_profile(self):
        version = "ram-usb-v16-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-bind=rehearse-one srvros.hsw-flip=pattern-and-return", config)
        self.assertEqual(config.replace(" srvros.hsw-flip=pattern-and-return", ""),
                         boot.limine_config("a"*16, version.replace("v16-", "v15-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_flip_once=True)

    def test_latch(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertEqual(result["display_writes"], 2)
        self.assertEqual([row["after"] for row in result["flips"]], [8, 9])
        self.assertFalse(result["ownership"])
        for before, after in (("before=8", "before=9"), ("latch=101", "latch=100"),
                              ("last=161", "last=130"), ("last=165", "last=164"),
                              ("hsw-flip: n=1", "missing"), ("retired=14","retired=13")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before,after))

    def test_mapping_retained_on_uncertain_transition(self):
        for fault in range(1,10):
            text = self.capture(fault)
            self.assertNotIn("completed=yes", text)
            self.assertIn("bound=1056 restored=0 invalidations=1", text)
            self.assertIn("retired=0 uncertain=1 writes=1", text)
