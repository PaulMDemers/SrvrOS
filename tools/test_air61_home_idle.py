import subprocess
import unittest

from air61_idle import wake_gaps
from hardware_boot import ROOT


class HomeIdleTests(unittest.TestCase):
    def run_case(self, case):
        return subprocess.check_output([ROOT/"build/tests/air61-idle-adapter",
                                        "opregion", str(case), "session"], text=True)

    def test_normal_home(self):
        text = self.run_case("normal")
        self.assertIn("hsw-phases: v=2 over_20ms=1 dropped=0 invalid=0", text)
        phases = [line.split() for line in text.splitlines() if line.startswith("hsw-phase: ")]
        self.assertEqual(len(phases), 1)
        seq, start, prepare, pre, flip, post, tail, peer, offset, turn = map(int, phases[0][2:])
        self.assertEqual(seq, 6)
        self.assertEqual((peer, offset, turn), (17, prepare+1, 25000))
        self.assertGreater(start, 0)
        self.assertGreaterEqual(pre, 25000)
        self.assertLess(max(prepare, flip, post, tail), 20000)
        stats = wake_gaps(text)
        self.assertEqual(stats["gaps"], 1998)
        self.assertEqual(stats["held_frames"], 4)
        self.assertGreater(stats["last_drop_us"], 900_000_000)
        self.assertEqual(stats["last_latch"], 2003)
        for old,new in (("hsw-home-adaptive:", "missing:"), ("last_latch=2003", "last_latch=100"),
                        ("held_frames=4", "held_frames=5")):
            with self.assertRaises(ValueError):
                wake_gaps(text.replace(old, new))
        failed = self.run_case("late-fault")
        self.assertIn("failed=1", failed)
        with self.assertRaises(ValueError):
            wake_gaps(failed)

    def test_adaptive(self):
        text = self.run_case("adaptive")
        self.assertIn("held_frames=4", text)
        stats = wake_gaps(text)
        self.assertEqual(stats["gaps"], 2)
        self.assertGreaterEqual(stats["total_us"], 330_000_000)

    def test_limits_and_exit(self):
        for case, count in ((0, 256), (7, 1), (8, 1)):
            with self.subTest(case=case):
                evidence = wake_gaps(self.run_case(case))
                self.assertEqual(evidence["gaps"], count)
                if case:
                    self.assertGreater(evidence["longest_us"], 120_000_000)

    def test_containment(self):
        for case in (1, 2, 3, 4, 5, 6, 9):
            with self.subTest(case=case):
                text = self.run_case(case)
                self.assertIn("failed=1", text)
                with self.assertRaises(ValueError):
                    wake_gaps(text)

    def test_reject_inconsistent_evidence(self):
        text = self.run_case(7)
        for old,new in (("writes=4 ", "writes=2 "), ("off_polls=1", "off_polls=0"),
                        ("pending=0", "pending=1"), ("gaps=1 ", "gaps=257 "),
                        ("restored=2112", "restored=0"), ("retired=16", "retired=15"),
                        ("checkpoints=4", "checkpoints=2"), ("released=1", "released=0")):
            self.assertIn(old, text)
            with self.assertRaises(ValueError):
                wake_gaps(text.replace(old, new))
