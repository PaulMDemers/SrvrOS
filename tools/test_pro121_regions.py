import unittest
from dataclasses import replace
from fractions import Fraction
from math import ceil

from pro121_regions import CLOCK, LINE, VTOTAL, Guards, Region, plan, profiles, workloads


class RegionTests(unittest.TestCase):
    def test_same_frame_even_when_individual_regions_fit(self):
        jump = [Region(0, 16, 0, 31000), Region(1584, 1600, 7000, 31000)]
        g = Guards()
        self.assertEqual([plan([r], 800, g)['target'] for r in jump], [1, 0])
        p = plan(jump, 800, g)
        self.assertEqual(p['target'], 1)
        self.assertGreater(p['delay_ns'], 0)
        self.assertIsNone(plan(jump, 800, replace(g, jitter_ns=500000)))
        self.assertIsNone(plan([Region(0, 1600, 0, 4489000)], 1645, g))

    def test_deadline_equality_and_wrap(self):
        g = Guards(0, 0, 0, 0)
        # Exactly 537 line periods between the end of line 262 and row 800.
        r = Region(800, 816, 0, 5440000)
        self.assertGreater(plan([r], 262, g)['delay_ns'], 0)
        self.assertEqual(plan([replace(r, latest_ns=5439999)], 262, g)['delay_ns'], 0)
        self.assertEqual(plan([r], 1645, g)['target'], 1)
        self.assertEqual(plan([r], 816, g)['delay_ns'], 0)

    def test_absolute_time_oracle(self):
        # Enumerate possible starts at zero or a previous scan's release.
        # Check both ends of the sampled line in absolute rational time.
        unit = Fraction(LINE, CLOCK)
        g = Guards()
        regions = [Region(320, 1088, 0, 1917000), Region(352, 1120, 927000, 1917000)]
        whole = [Region(320, 1120, 0, 1917000)]
        gain = 0
        for line in range(VTOTAL):
            def valid(t, frame):
                for r in regions:
                    first = line*unit+t+r.earliest_ns
                    last = (line+1)*unit+t+r.latest_ns+70000
                    if (first < ((frame-1)*VTOTAL+r.bottom+2)*unit or
                            last >= (frame*VTOTAL+r.top-8)*unit):
                        return False
                return True

            candidates = {0}
            for r in regions:
                for turn in range(-1, 3):
                    candidates.add(ceil((turn*VTOTAL+r.bottom+2-line)*unit)-r.earliest_ns)
            feasible = [(t, f) for t in candidates if 0 <= t < VTOTAL*unit
                        for f in range(3) if valid(t, f)]
            p = plan(regions, line, g)
            self.assertEqual((p['delay_ns'], p['target']), min(feasible))
            self.assertTrue(valid(p['last_delay_ns'], p['target']))
            self.assertFalse(valid(p['last_delay_ns']+1, p['target']))
            baseline = plan(whole, line, g)
            self.assertLessEqual(p['delay_ns'], baseline['delay_ns'])
            gain += p['delay_ns'] == 0 < baseline['delay_ns']
        self.assertEqual(gain, 32)

    def test_pool_order_and_rounding(self):
        rects = workloads()['cursor']
        pairs = [dict(rect=r, pre=dict(begin=t, end=t+1), post=dict(end=t+3))
                 for r, t in zip(rects, (100, 111, 120))]
        groups = [dict(n=i, indices=[0, 1, 2]) for i in range(6)]
        samples = [dict(start=90, ordered=40+i) for i in range(6)]
        p = profiles(groups, pairs, samples, rects)
        self.assertEqual([r.earliest_ns for r in p['separate']], [0, 9000, 18000])
        self.assertEqual([r.latest_ns for r in p['separate']], [36000]*3)
        self.assertEqual(p['hypothetical_post'][0].latest_ns, 4000)
        with self.assertRaises(ValueError):
            profiles(groups[:-1], pairs, samples, rects)
        samples[0]['ordered'] = 30
        with self.assertRaises(ValueError):
            profiles(groups, pairs, samples, rects)

    def test_bad_inputs(self):
        for line in (-1, VTOTAL, True, None):
            with self.assertRaises(ValueError):
                plan([Region(0, 8, 0, 1)], line, Guards())
        with self.assertRaises(ValueError):
            plan([], 0, Guards())
        with self.assertRaises(ValueError):
            Region(1, 8, 0, 1)
        with self.assertRaises(ValueError):
            Guards(completion_ns=-1)
