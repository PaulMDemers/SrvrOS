import subprocess
import unittest

from pro112_aerlog import captured


class HeaderCapture(unittest.TestCase):
    def test_capture(self):
        final = subprocess.check_output(["build/tests/pro112-aerlog", "emit"], text=True)
        boot = final.split("pro112-fence-state: phase=3")[0]
        result = captured(boot, final)
        self.assertEqual((result["packet"], result["target"], result["register"]),
                         ("CfgRd0", "02:00.0", "0x11c"))
        for old, new in (("guards=3", "guards=2"), ("stable=1", "stable=0"),
                         ("reads=8", "reads=9"), ("copy=1", "copy=0"),
                         ("dw1=", "dw2="), ("deadbeef", "ffffffff"),
                         ("writes=0", "writes=1"), ("attach=0", "attach=1"),
                         ("held=1", "held=0"), ("deadbeef", "deadbeea")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                captured(boot.replace(old, new, 1), final.replace(old, new, 1))
        with self.assertRaises(ValueError):
            captured(boot, final.replace("deadbeef", "deadbeea"))
        lines = final.splitlines()
        lines[3], lines[4] = lines[4], lines[3]
        with self.assertRaises(ValueError):
            captured(boot, "\n".join(lines))
        for i in range(4, 7):
            with self.assertRaises(ValueError):
                captured(boot, final + lines[i] + "\n")
