import unittest
from collections import Counter

from pro121_bands import (CLOCK, HEIGHT, LINE, MAX_RETRY, VTOTAL, WIDTH, Guards, Surface,
                          decide, divide, present, windows, workloads)


class BandTests(unittest.TestCase):
    def test_exact_partition_and_order(self):
        for rects in [workloads()['window_move'], workloads()['full'],
                      [(7, 3, 11, 16), (7, 3, 11, 16), (0, 1599, 1, 1)]]:
            for h in (8, 104, 128, HEIGHT):
                strips = divide(rects, h, 4489000, 0)
                actual = [[] for _ in range(HEIGHT)]
                for b in strips:
                    for x, y, w, rows in b.pieces:
                        self.assertTrue(b.region.top <= y < y+rows <= b.region.bottom)
                        self.assertLessEqual(b.region.bottom-b.region.top, h)
                        for row in range(y, y+rows):
                            actual[row].append((x, w))
                for row in range(HEIGHT):
                    self.assertEqual(actual[row], [(x, w) for x, y, w, rows in rects
                                                   if y <= row < y+rows])

    def test_invalid_geometry_and_timing(self):
        for h in (0, -8, 127, HEIGHT+8, True):
            with self.assertRaises(ValueError):
                divide(workloads()['full'], h, 100, 0)
        for rects in ([], [(WIDTH-1, 0, 2, 1)], [(0, -1, 2, 2)]):
            with self.assertRaises(ValueError):
                divide(rects, 8, 100, 0)
        with self.assertRaises(ValueError):
            divide(workloads()['full'], 8, 0, 0)

    def test_independent_scan_intervals(self):
        # Place each strip on an absolute clock. Check latest possible
        # visibility and earliest overwrite against a single scan generation.
        for name, cost, height in [('window_move', 1917000, 96), ('full', 4489000, 104),
                                   ('window_move', 1917000, 128), ('full', 4489000, 128)]:
            strips = divide(workloads()[name], height, cost, MAX_RETRY)
            for shared in (False, True):
                regions = windows(strips, shared)
                for line in range(VTOTAL):
                    action, p = decide(regions, line, Guards())
                    targets = set(range(3))
                    for b in strips:
                        first = line*LINE+b.region.earliest_ns*CLOCK
                        end = strips[-1] if shared else b
                        last = (line+1)*LINE+(end.region.latest_ns+70000)*CLOCK
                        targets = {t for t in targets
                                   if first >= ((t-1)*VTOTAL+b.region.bottom+2)*LINE
                                   and last < (t*VTOTAL+b.region.top-8)*LINE}
                    self.assertEqual(action == 'admit', bool(targets))
                    if targets:
                        self.assertEqual(targets, {p['target']})

    def test_recorded_phases_and_controls(self):
        for name, cost, lines, expected in [
                ('window_move', 1917000, [1209, 807, 1081, 1318, 915, 513],
                 dict(scheduled=5, retry_scheduled=1)),
                ('full', 4489000, [1523, 1140, 1376, 1632, 1229, 825],
                 dict(scheduled=5, fallback_miss=1))]:
            ram = Surface()
            counts = Counter()
            for generation, line in enumerate(lines, 1):
                ram.compose(workloads()[name], generation)
                counts[present(ram, 128, cost, MAX_RETRY, line, Guards())] += 1
                self.assertEqual(ram.front, ram.back)
                self.assertFalse(ram.pending)
            self.assertEqual(counts, expected)
        ram.compose(workloads()['full'], 7)
        self.assertEqual(present(ram, 128, cost, MAX_RETRY, 1523, Guards(), shared=True),
                         'fallback_no_window')
        ram.compose(workloads()['full'], 8)
        self.assertEqual(present(ram, 96, cost, MAX_RETRY, 1523, Guards()), 'fallback_budget')

    def test_injected_misses_and_repair_at_every_strip(self):
        args = (128, 4489000, MAX_RETRY, 1523, Guards())
        for i in range(13):
            for fault in ('late_at', 'overrun_at'):
                ram = Surface()
                ram.compose(workloads()['full'], 1)
                result = present(ram, *args, **{fault: i})
                if i == 0 and fault == 'late_at':
                    self.assertEqual(result, 'fallback_late')
                    self.assertFalse(ram.pending)
                    continue
                self.assertEqual(result, 'aborted' if fault == 'late_at' else 'overrun')
                rows = min(HEIGHT, (i+(fault == 'overrun_at'))*128)
                self.assertEqual(ram.front.count(1), rows*WIDTH)
                self.assertTrue(ram.repair)
                self.assertEqual(ram.pending, workloads()['full'])
                ram.compose([(0, 0, 1, 1)], 2)
                self.assertEqual(present(ram, *args), 'fallback_repair')
                self.assertEqual(ram.front[0], 2)
                self.assertEqual(ram.front.count(1), WIDTH*HEIGHT-1)

    def test_preferred_heights(self):
        for name, height, cost, count in [('window_move', 96, 1917000, 1488),
                                          ('full', 104, 4489000, 1420)]:
            strips = divide(workloads()[name], height, cost, MAX_RETRY)
            regions = windows(strips, False)
            self.assertEqual(sum(decide(regions, line, Guards())[0] == 'admit'
                                 for line in range(VTOTAL)), count)
            for i in range(len(strips)):
                ram = Surface()
                ram.compose(workloads()[name], 1)
                args = (height, cost, MAX_RETRY, 1209, Guards())
                self.assertEqual(present(ram, *args, overrun_at=i), 'overrun')
                self.assertTrue(ram.pending)
                self.assertEqual(present(ram, *args), 'fallback_repair')
                self.assertEqual(ram.front, ram.back)

    def test_stale_retry(self):
        surface = Surface()
        surface.compose(workloads()['window_move'], 1)
        self.assertEqual(present(surface, 128, 1917000, MAX_RETRY, 513, Guards(),
                                 stale_retry=True), 'fallback_invalid')
