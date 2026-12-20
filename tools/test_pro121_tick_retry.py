import copy
from pathlib import Path
import tempfile
import unittest

from pro121_tick_retry import (TURN, admits, calibrate, classify, counts,
                               load, next_wake, phase_sweep, score)


def example():
    first = dict(top=128,bottom=1320,cost=3321,age=5,line=340,bytes=7438592)
    return dict(first=first,last=dict(first,line=1327),fit=1,gap=10000,
                spans=dict(sleep=dict(start=15,blocked=785),compose=dict(elapsed=9050)))


class TickPrediction(unittest.TestCase):
    def test_wake_rollover(self):
        self.assertEqual(next_wake(15,15),10015)
        self.assertEqual(next_wake(14,15),10014)
        self.assertEqual(next_wake(16,15),16)
        self.assertEqual(next_wake(-20,15),9980)
        self.assertEqual(next_wake(10040,15),40)

    def test_continuous_interval(self):
        # Exact admissible interval from the previous scan's bottom to the
        # strict top deadline. Compare independently of modular subtraction.
        first = example()['first']
        for line in (0,340,1319,1323,1645):
            first['line'] = line
            for gap in range(4000,23000,73):
                for tol in (0,500,1000):
                    expected = False
                    for turn in range(4):
                        lo = turn*TURN+1322-line
                        hi = (turn+1)*TURN+128-9-line-(3371*537//5440+1)
                        if max(lo*5440,(gap-tol)*537) <= min(hi*5440,(gap+tol)*537):
                            expected = True
                    self.assertEqual(admits(first,gap,tol),expected)
        with self.assertRaises(ValueError):
            admits(first,100,-1)

    def test_prior_cost_and_startup(self):
        p = example()
        self.assertIsNone(calibrate([],p['first']))
        self.assertEqual(calibrate([p],p['first']),(9050,150,9050))
        self.assertEqual(calibrate([p],dict(p['first'],bytes=3719296)),(4525,150,9050))
        self.assertTrue(classify(p['first'],9900,None)['scaled'])
        self.assertFalse(classify(p['first'],9900,calibrate([p],p['first']))['scaled'])

    def test_edge_keeps_alternate_wake_only_near_entry(self):
        first = example()['first']
        for wake, wanted in [(10010,True),(9800,True),(9500,False)]:
            d = classify(first,wake,(9750,150,9750))
            self.assertFalse(d['scaled_1000'])
            self.assertEqual(d['edge_250'],wanted)

    def test_phase_error_does_not_change_modeled_outcomes(self):
        rows = [example() for _ in range(3)]
        for offset in (-250,0,250):
            totals = phase_sweep(rows,1,offset)
            for result in totals.values():
                self.assertEqual(result['kept']+result['lost'],totals['fixed']['kept'])

    def test_no_outcome_or_future_leak(self):
        rows = [example() for _ in range(4)]
        altered = copy.deepcopy(rows)
        altered[1]['last']['bytes'] *= 2
        altered[1]['spans']['compose']['elapsed'] = 2300
        altered[1]['gap'] = 5000
        altered[1]['fit'] = 0
        for freeze in (False,True):
            a = score(rows,train=1,freeze=freeze)
            b = score(altered,train=1,freeze=freeze)
            for k in a:
                self.assertEqual(1 in a[k]['kept'],1 in b[k]['false'])
                if freeze:
                    self.assertEqual(a[k]['kept'],sorted(b[k]['kept']+b[k]['false']))

    def test_sweep_conservation(self):
        rows = [example() for _ in range(4)]
        for m in score(rows).values():
            self.assertEqual(sum(counts(m).values()),4)
        for m in phase_sweep(rows,1).values():
            self.assertEqual(sum(m.values()),300)

    def test_wrong_archive(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)/'exit.log'
            p.write_text('unverified')
            with self.assertRaises(ValueError):
                load(p)
