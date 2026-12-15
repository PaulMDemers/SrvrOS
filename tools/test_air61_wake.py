import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class WakeTests(unittest.TestCase):
    adapter = boot.ROOT / "build/tests/air61-wake-adapter"

    def test_profile(self):
        version = "ram-usb-v13-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16,version)
        self.assertIn("srvros.hsw-wake=kernel-bit-once",config)
        self.assertIn("srvros.hsw-opregion=observe",config)
        self.assertNotIn("hsw-wake",boot.limine_config("a"*16,version.replace("v13-", "v12-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_wake_once=True)

    def capture(self, fault):
        if not self.adapter.is_file():
            self.skipTest("make test-air61-wake builds the adapter")
        return subprocess.check_output([self.adapter,"opregion",str(fault)],text=True)

    def test_release(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertTrue(result["released"] and result["restored"])
        self.assertFalse(result["hardware_authority"])
        self.assertEqual(result["first_request_ack"], [1, 1])
        for before,after in (("last=1,1","last=0,1"),("first=1,1","first=0,1"),
                             ("thread=0 ready=1","thread=7 ready=1"),
                             ("released=1","released=0"),("restored=1","restored=0"),
                             ("retired=7","retired=6"),("thread=0 polls","thread=1 polls"),
                             ("pass=1 raw=0","pass=1 raw=32"),("writes=2 acked","writes=3 acked"),
                             ("fields=0,0,","fields=1,0,")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before,after))

    def test_enabled_stays_observational(self):
        result = wake_observation(self.capture(6))
        self.assertTrue(result["rings"][0]["enabled"])
        self.assertFalse(result["ownership"])

    def test_refusals(self):
        for fault in range(1,6):
            text = self.capture(fault)
            self.assertNotIn("completed=yes",text)
            self.assertIn("writes=2 acked=1" if fault==5 else "writes=0 acked=0",text)
            if fault in (3,5):
                self.assertIn("uncertain=1",text)
