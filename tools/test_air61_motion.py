import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class MotionTests(unittest.TestCase):
    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-motion-adapter",
                                        "opregion", str(fault)], text=True)

    def test_profile(self):
        version = "ram-usb-v17-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-bind=two-private srvros.hsw-flip=motion-and-return",config)
        self.assertNotIn("pattern-and-return", config)
        for single in (True, False):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume="1234abcd",haswell_motion=True,haswell_flip_once=single)

    def test_motion(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertTrue(result["motion"]["consecutive"])
        self.assertEqual(result["display_writes"],181)
        self.assertEqual(result["ggtt_writes"],4224)
        self.assertEqual(result["motion"]["missed_refreshes"],0)
        self.assertFalse(result["hardware_authority"])
        late = text.replace("first=280 latch=281 last=284","first=281 latch=282 last=285")
        self.assertEqual(wake_observation(late)["motion"]["missed_refreshes"],1)
        for before,after in (("n=90 first=190","n=90 first=189"),("n=91 ","n=90 "),
                             ("tiles=35904","tiles=1"),("retained=3","retained=1"),
                             ("second=343932928","second=335544320"),("guards=1","guards=0"),
                             ("released=0 gpu_writes","released=1 gpu_writes")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before,after))

    def test_no_unbind_on_fault(self):
        for fault in range(1,10):
            text = self.capture(fault)
            self.assertNotIn("completed=yes",text)
            self.assertIn("bound=2112 restored=0 invalidations=1",text)
            self.assertIn("retired=0 uncertain=1 writes=1",text)
