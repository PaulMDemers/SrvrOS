import unittest
from dataclasses import replace

from pro121_scanline import CLOCK, LINE, VTOTAL, Scenario, batch, decide, sweep, timing, workloads


class ScanlineTests(unittest.TestCase):
    def setUp(self):
        self.s = Scenario(2000, 5000, 200, 50000, 20000, 8, 2, 50000)
        self.cursor = batch(workloads()['cursor'])

    def test_clipping_and_tile_rows(self):
        b = batch([(-1, 7, 2, 2), (2560, 0, 10, 10), (0, 7, 1, 1)])
        self.assertEqual((b.top, b.bottom, b.payload, b.rows, b.copies), (0, 16, 12, 3, 2))
        self.assertEqual(batch([(2559, 1599, 16, 16)]).payload, 4)
        for rects in ([], [(0, 0, 0, 1)], [(0, -10, 1, 5)], [(0, 1.1, 2, 2)]):
            with self.assertRaises(ValueError):
                batch(rects)

    def test_independent_frame_timeline(self):
        # Absolute time oracle. All writes must fit between two successive
        # scans of the same batch, including when line zero occurs mid-copy.
        for rects in [*workloads().values(), [(3, 1599, 1, 1)], [(0, 0, 1, 1)]]:
            b = batch(rects)
            for s in (self.s, replace(self.s, jitter_ns=500000),
                      replace(self.s, bytes_per_us=500)):
                for line in range(VTOTAL):
                    earliest = line*LINE
                    latest = (line+1)*LINE + (15000+s.cost(b))*CLOCK
                    fits = any((origin+b.bottom+s.trailing_lines)*LINE <= earliest and
                               latest < (origin+VTOTAL+b.top-s.prefetch_lines)*LINE
                               for origin in (-VTOTAL, 0))
                    self.assertEqual(decide(b, line, 15000, s) == 'fits_model', fits)

    def test_batch_cannot_split(self):
        rects = workloads()['long_jump']
        self.assertTrue(all(decide(batch([r]), 800, 0, self.s) == 'fits_model' for r in rects))
        self.assertEqual(decide(batch(rects), 800, 0, self.s), 'scanout')
        self.assertEqual(decide(self.cursor, 1645, 0, self.s), 'fits_model')
        self.assertEqual(decide(self.cursor, 833, 0, self.s), 'scanout')
        self.assertEqual(decide(self.cursor, 834, 0, self.s), 'fits_model')

    def test_exact_deadline_and_one_ns_margin(self):
        # 537 lines are exactly 5,440,000 ns at this clock.
        line = self.cursor.top - 1 - self.s.prefetch_lines - 537
        s = replace(self.s, completion_ns=self.s.completion_ns+5440000-self.s.cost(self.cursor))
        self.assertEqual(decide(self.cursor, line, 0, s), 'deadline')
        self.assertEqual(decide(self.cursor, line, 0, replace(s, jitter_ns=s.jitter_ns-1)),
                         'fits_model')
        self.assertEqual(decide(self.cursor, line, 1, replace(s, jitter_ns=s.jitter_ns-1)),
                         'deadline')

    def test_no_bounds_or_stale_sample(self):
        self.assertEqual(decide(self.cursor, 1000, 0, None), 'unbounded')
        for line, age in ((1646, 0), (-1, 0), (1000, 50001), (1000, -1), (1000, None)):
            self.assertEqual(decide(self.cursor, line, age, self.s), 'stale_or_invalid')
        for fields in (dict(bytes_per_us=0), dict(jitter_ns=-1), dict(completion_ns=None)):
            with self.assertRaises(ValueError):
                replace(self.s, **fields)

    def test_sensitivity(self):
        for scenario, expected in ((self.s, [1593, 25, 485, 0]),
                                   (replace(self.s, jitter_ns=500000), [1548, 0, 441, 0]),
                                   (replace(self.s, bytes_per_us=500), [1592, 24, 0, 0])):
            cases = sweep(scenario, 15000)['workloads']
            self.assertEqual([case['phases'].get('fits_model', 0) for case in cases.values()],
                             expected)

    def test_capture_timing(self):
        display = dict(inherited_layout=dict(horizontal_total=2720, vertical_total=1646,
                                             image_bytes=16384000, blank_lines=46, tiling='X'),
                       rows=dict(pipe=[dict(pipe=0, sample=0, frames=930, line=1254),
                                       dict(pipe=0, sample=1, frames=931, line=1590)],
                                 sample=[dict(sample=0, begin_us=840956, end_us=840969),
                                         dict(sample=1, begin_us=861028, end_us=861037)]))
        self.assertEqual(timing(display)['delta_lines'], 1982)
        display['rows']['pipe'][1]['frames'] += 1
        with self.assertRaises(ValueError):
            timing(display)
