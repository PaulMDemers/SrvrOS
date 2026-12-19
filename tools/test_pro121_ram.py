import unittest
from dataclasses import replace

from pro121_ram import MAX_AGE, MAX_RETRY, Sample, Surface, opportunity
from pro121_regions import Guards, Region, plan, workloads
from pro121_scanline import CLOCK, LINE, VTOTAL, WIDTH


class RamTests(unittest.TestCase):
    def setUp(self):
        self.rects = workloads()['cursor']
        self.regions = [Region(800, 816, 0, 32000), Region(816, 832, 8000, 32000),
                        Region(816, 832, 18000, 32000)]
        self.g = Guards()
        self.s = Sample(100, 0, 0, 1)
        self.front = Surface()
        self.front.compose(self.rects, 1)

    def show(self, s=None, starts=None, ordered=31000, **kw):
        return self.front.present(s or self.s, self.rects, self.regions,
                                  starts or [0, 11000, 20000], ordered, self.g, **kw)

    def test_deadline_boundaries(self):
        s = replace(self.s, line=776)
        end = plan(self.regions, s.line, self.g)['last_delay_ns']
        self.assertTrue(0 < end < MAX_AGE)
        self.assertEqual(self.show(replace(s, now=end+1)), 'fallback_miss')
        self.front.compose(self.rects, 2)
        self.assertEqual(self.show(replace(s, now=end, generation=2),
                                   ordered=82000, completion_ns=20000), 'scheduled')
        self.assertEqual(self.front.front.count(2), 512)
        self.assertEqual(self.show(), 'empty')

    def test_retry_rechecks_phase_and_bounds(self):
        s = replace(self.s, line=800)
        for interval in (0, MAX_RETRY+1):
            self.assertEqual(opportunity(self.regions, s, 1, self.g, interval, False)[0], 'miss')
        self.assertEqual(self.show(s, next_ns=MAX_RETRY), 'retry')
        self.assertFalse(any(self.front.front))
        self.assertEqual(self.front.pending, self.rects)
        bad = replace(s, stamp=MAX_RETRY, now=MAX_RETRY)
        self.assertEqual(self.show(bad, next_ns=MAX_RETRY), 'fallback_miss')
        self.assertFalse(self.front.pending)
        self.assertEqual(self.front.front, self.front.back)

    def test_expired_prediction_and_changed_damage(self):
        s = replace(self.s, line=800)
        self.assertEqual(self.show(s, next_ns=MAX_RETRY), 'retry')
        self.assertEqual(self.show(), 'fallback_stale_retry')
        self.front.compose(self.rects, 2)
        self.assertEqual(self.show(replace(s, generation=2), next_ns=MAX_RETRY), 'retry')
        self.front.compose([(0, 0, 1, 1)], 3)
        self.assertEqual(self.show(), 'fallback_changed_damage')
        self.assertEqual(self.front.front[0], 3)
        self.assertEqual(self.front.front.count(2), 512)

    def test_invalid_samples_no_prediction(self):
        for change in [dict(coherent=False), dict(generation=2), dict(now=MAX_AGE+1),
                       dict(stamp=1), dict(line=VTOTAL), dict(line=-1), dict(line=True)]:
            s = replace(self.s, **change)
            self.assertEqual(opportunity(self.regions, s, 1, self.g, MAX_RETRY, False),
                             ('invalid', None))
        self.assertEqual(self.show(replace(self.s, coherent=False)), 'fallback_invalid')

    def test_partial_failure_is_not_rolled_back(self):
        self.assertEqual(self.show(fail_at=1), 'aborted')
        self.assertEqual(self.front.front[800*WIDTH+1200], 1)
        self.assertEqual(self.front.front[816*WIDTH+1216], 0)
        self.assertEqual(self.front.fallback('repair', fail=True), 'fallback_failed')
        self.assertTrue(self.front.repair)
        self.assertEqual(self.front.pending, self.rects)
        self.assertEqual(self.show(), 'fallback_repair')
        self.assertEqual(self.front.front.count(1), 512)
        self.assertFalse(self.front.repair)

    def test_actual_copy_timing(self):
        for case in ([0, 7999, 20000], [0, 82000, 83000]):
            self.assertEqual(self.show(starts=case, ordered=85000), 'aborted')
            self.assertEqual(self.front.front.count(self.front.generation),
                             256)
            self.assertEqual(self.show(), 'fallback_repair')
            self.front.compose(self.rects, self.front.generation+1)
            self.s = replace(self.s, generation=self.front.generation)

    def test_late_ordering_or_visibility_requires_repair(self):
        for i, fault in enumerate([dict(ordered=82001), dict(completion_ns=20001)], 1):
            self.assertEqual(self.show(**fault), 'overrun')
            self.assertEqual(self.front.front, self.front.back)
            self.assertTrue(self.front.pending)
            self.assertEqual(self.show(), 'fallback_repair')
            self.front.compose(self.rects, i+1)
            self.s = replace(self.s, generation=i+1)

    def test_bad_profile_and_geometry_fail_before_copy(self):
        with self.assertRaises(ValueError):
            self.show(starts=[0, 11000, 10000])
        with self.assertRaises(ValueError):
            self.front.compose([(2559, 0, 2, 1)], 2)
        self.regions[0] = Region(0, 16, 0, 32000)
        with self.assertRaises(ValueError):
            self.show()
        self.assertFalse(any(self.front.front))

    def test_all_retry_predictions_at_both_phases(self):
        count = 0
        for line in range(VTOTAL):
            s = replace(self.s, line=line)
            action, _ = opportunity(self.regions, s, 1, self.g, MAX_RETRY, False)
            if action != 'retry':
                continue
            count += 1
            for phase in (0, LINE-1):
                actual = (line+(phase+MAX_RETRY*CLOCK)//LINE) % VTOTAL
                for age in (0, MAX_AGE):
                    fresh = Sample(actual, MAX_RETRY, MAX_RETRY+age, 1)
                    self.assertEqual(opportunity(self.regions, fresh, 1, self.g, 0, True)[0],
                                     'admit')
        self.assertGreater(count, 0)
