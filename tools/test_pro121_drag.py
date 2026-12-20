"""Run after make build/tests/pro121-drag."""
import unittest
from pro121_drag import available, fixture, long_gaps, survives, sweep, VTOTAL


class Drag(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cases = fixture()

    def test_whole_matches_desktop(self):
        self.assertEqual(len(self.cases), 7)
        for case in self.cases.values():
            self.assertGreater(case['stale'],0)
            actual = sweep(case,[10000])
            self.assertEqual((actual['fits'],actual['retries']),case['reference'])

    def test_no_per_strip_visibility_assumption_in_shared_case(self):
        for case in self.cases.values():
            whole = available(case,1,False,5)
            for count in case['bands']:
                shared = available(case,count,False,5)
                self.assertLessEqual(shared,whole)
                self.assertLessEqual(shared,available(case,count,True,5))

    def test_ordered_common_refresh(self):
        for case in self.cases.values():
            for n, parts in case['bands'].items():
                # Independent target enumeration. Even the last strip must
                # have been scanned before the first store may start.
                expected = set()
                for line in range(VTOTAL):
                    for target in (0,1):
                        if line < (target-1)*VTOTAL+case['bottom']+2:
                            continue
                        if all((line+1)*5440+(5+cost)*537 < (target*VTOTAL+top-8)*5440
                               for top,cost in parts):
                            expected.add(line)
                self.assertEqual(available(case,n,True,5),expected)

    def test_growth_and_gap(self):
        base = self.cases['help']
        gaps = [10000,10500,11000,12000]
        self.assertEqual(list(sweep(base,gaps)['recoveries'].values()),[110,65,16,0])
        changed = sweep(base,gaps,next_case=self.cases['diagonal'])
        self.assertEqual(changed['recoveries'][10000],79)
        self.assertEqual(long_gaps(base,dict(gap_sum_us=582123,gap_max_us=20444,retries=43)),
                         dict(min_count=8,possible_help_starts=0,allowed_help_starts=115))

    def test_wrapped_interval(self):
        self.assertEqual(survives({1645},{1645,0},1,10),{1645})
        self.assertFalse(survives({1645},{0},1,10))
        self.assertFalse(survives({0},{0,1},0,16675))
