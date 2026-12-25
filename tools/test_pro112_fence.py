import subprocess
import unittest

from pro112_fence import states


class Fence(unittest.TestCase):
    def test_replay(self):
        final = subprocess.check_output(["build/tests/pro112-fence", "normal"], text=True)
        boot = "\n".join(final.splitlines()[:4])
        self.assertEqual(states(boot, final)["polls"], 1)
        lost = subprocess.check_output(["build/tests/pro112-fence", "lost"], text=True)
        with self.assertRaises(ValueError):
            states(boot, lost)
        for old, new in [("held=1", "held=0"), ("08100402", "08100406"), ("123c10", "323c10"),
                         ("ue=0x0000000000008000", "ue=0x0000000000000000"),
                         ("writes=1", "writes=2"), ("polls=1", "polls=1001"),
                         ("us=20003", "us=19999"), ("phase=3", "phase=2")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                states(boot.replace(old, new), final.replace(old, new))
        with self.assertRaises(ValueError):
            states("", final)
