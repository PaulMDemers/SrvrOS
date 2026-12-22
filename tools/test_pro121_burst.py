import unittest

from pro121_burst import CLOCK, LINE, VTOTAL, Guards, batch, coverage, targeted, window
from test_pro121_presenter import profile


class BurstTests(unittest.TestCase):
    def test_every_phase_against_direct_deadlines(self):
        for name in ('window_move', 'full'):
            strips = profile(name)
            hazards = [batch(s.pieces) for s in strips]
            total = sum(s.cost_ns for s in strips)
            for stall in (0, 500000, 2000000, 10000000):
                for shared in (False, True):
                    lo, hi = window(strips, Guards(jitter_ns=stall), shared)
                    for line in range(-VTOTAL, VTOTAL):
                        elapsed = stall+20000
                        fits = True
                        for s, b in zip(strips, hazards, strict=True):
                            elapsed += s.cost_ns
                            finish = total+stall+20000 if shared else elapsed
                            if (line+VTOTAL < b.bottom+2 or
                                    finish*CLOCK >= (b.top-8-line-1)*LINE):
                                fits = False
                                break
                        self.assertEqual(lo <= line < hi, fits)

    def test_strict_equality(self):
        # 5440 us is exactly 537 lines at nominal timing.
        strips = profile('window_move')
        stall = 5440000-20000-sum(s.cost_ns for s in strips)
        self.assertEqual(window(strips, Guards(jitter_ns=stall), True)[1], 320-9-537)
        self.assertEqual(window(strips, Guards(jitter_ns=stall-1), True)[1], 320-9-536)

    def test_sensitivity(self):
        g = Guards(jitter_ns=500000)
        self.assertEqual(window(profile('window_move'), g, True), (-524, 65))
        self.assertEqual(window(profile('full'), g, False), (-44, -44))
        self.assertEqual(window(profile('full'), Guards(jitter_ns=0), False), (-44, -41))
        for width in (1, 589, VTOTAL):
            ideal = targeted(width)
            self.assertLess(ideal['center_tolerance_ns']*2*CLOCK, width*LINE)
            self.assertGreaterEqual(ideal['max_wait_ns']*CLOCK, (VTOTAL-width)*LINE)

    def test_phase_coverage(self):
        stamps = [n*10000 for n in range(12)]
        self.assertEqual(coverage(VTOTAL, stamps, 1)['worst_us'], 0)
        self.assertEqual(coverage(1, stamps, 2)['incomplete_windows'], 2)
        self.assertEqual(coverage(589, stamps, 1)['worst_us'], 40000)
        self.assertEqual(coverage(589, stamps, 2)['worst_us'], 80000)
        self.assertIsNone(coverage(589, stamps, 1, 1)['worst_us'])
        with self.assertRaises(ValueError):
            targeted(0)
        with self.assertRaises(ValueError):
            coverage(589, stamps, 3)
        with self.assertRaises(ValueError):
            window([], Guards(), True)
