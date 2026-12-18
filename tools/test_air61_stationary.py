import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import wake_observation


class StationaryTests(unittest.TestCase):
    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-stationary-adapter",
                                        "opregion", str(fault)], text=True)

    def test_opt_in(self):
        version = "ram-usb-v16-hsw-stationary-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-wake=stationary-cycle", config)
        self.assertEqual(config.replace("stationary-cycle", "kernel-bit-once"),
                         boot.limine_config("a"*16, version.replace("hsw-stationary", "hsw")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_stationary=True)

    def test_handback(self):
        text = self.capture(0)
        with self.assertRaises(ValueError):
            wake_observation(text)
        report = wake_observation(text, stationary=True)
        self.assertEqual(report["wake_writes"], 4)
        self.assertEqual(report["display_writes"], 2)
        gap = report["stationary"]
        wake_observation(text.replace(f"after={gap['after']}", f"after={gap['before']}"), stationary=True)
        for old,new in (("writes=4 ", "writes=2 "), ("off_polls=1", "off_polls=0"),
                        ("hsw-stationary:", "missing:"), ("retired=14", "retired=13"),
                        (f"gap_us={gap['us']}", "gap_us=210001"), ("on_polls=1", "on_polls=4097"),
                        (f"before={gap['before']}", "before=4294967295")):
            with self.assertRaises(ValueError):
                wake_observation(text.replace(old,new), stationary=True)

    def test_containment(self):
        for fault in range(1,10):
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                wake_observation(self.capture(fault), stationary=True)

    def three(self, fault=0, index=1):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-stationary-adapter",
                                        "opregion", str(fault), str(index)], text=True)

    def test_three(self):
        version = "ram-usb-v16-hsw-stationary-three-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-wake=stationary-three", config)
        self.assertNotIn("stationary-cycle", config)
        text = self.three()
        report = wake_observation(text, stationary="three")
        self.assertEqual(len(report["stationary"]), 3)
        self.assertEqual(report["wake_writes"], 8)
        self.assertEqual(report["display_writes"], 2)
        with self.assertRaises(ValueError):
            wake_observation(text, stationary=True)
        for old,new in (("writes=8 ", "writes=4 "), ("n=1 gap_us", "n=2 gap_us"),
                        ("n=2 gap_us=2", "n=2 gap_us=3"), ("hsw-stationary: n=0", "missing")):
            with self.assertRaises(ValueError):
                wake_observation(text.replace(old,new), stationary="three")

    def test_three_containment(self):
        for index in (1,2,3):
            for fault in range(1,10):
                with self.subTest(index=index, fault=fault), self.assertRaises(ValueError):
                    wake_observation(self.three(fault, index), stationary="three")
