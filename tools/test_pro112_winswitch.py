import subprocess
import unittest

from pro112_winswitch import EXIT, ROUND_TRIP, receipt


class WindowSwitch(unittest.TestCase):
    def test_replay(self):
        def run(mode):
            return subprocess.check_output(["build/tests/pro112-winswitch", mode], text=True)

        final = run("normal")
        boot = final.split("pro112-fence-state: phase=3")[0]
        self.assertTrue(receipt(boot, final)["verified_through_exit"])
        for case in ("lost", "drift"):
            with self.assertRaises(ValueError):
                receipt(boot, run(case))
        for old, new in ((ROUND_TRIP, ""), (EXIT, ""), (EXIT, EXIT+"\n"+EXIT),
                         ("writes=2", "writes=3"), ("1810a000", "1810b000"),
                         ("18001000", "18000000"), ("loads=0", "loads=1"),
                         ("ok=1", "ok=0"), ("us=40004", "us=40002"),
                         ("attach=0", "attach=1"), (EXIT, "pro112-cc: unexpected\n"+EXIT)):
            with self.subTest(old=old), self.assertRaises(ValueError):
                receipt(boot.replace(old, new), final.replace(old, new))
        with self.assertRaises(ValueError):
            receipt(boot.replace(ROUND_TRIP, ""), final)
