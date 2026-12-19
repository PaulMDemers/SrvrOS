import unittest

from pro121_timer import correlate, measure
from test_pro121_copy import fixture


def example():
    cycle = fixture().splitlines()
    lines = [cycle[0]]
    pairs = []
    for i in range(48):
        arm = 100000+30000*i
        wake = arm+(10000 if i % 2 else 20000)
        lines.append(f'pro121-timer: {i} {arm} {wake+40} {arm-2} {wake+42} '
                     f'{wake-arm} 30 30 1 1 0 {wake} {wake+30} 2')
        if i >= 24:
            pairs.append(dict(index=i-24, rect=(0, (i-24)%15*104, 2560, 104),
                              pre=dict(begin=arm+20), post=dict(end=arm+320),
                              nominal_consistent=True))
    lines.append('pro121-timer-end: samples=48 loads=24 joined=1 schedule=0')
    return '\n'.join(lines+cycle[-5:]), pairs


class TimerTests(unittest.TestCase):
    def test_separate_dispatch(self):
        text, pairs = example()
        report = measure(text)
        correlate(report, pairs)
        self.assertEqual(report['matched'], 24)
        for name, case in report['cases'].items():
            self.assertEqual(case['samples'], 12)
            self.assertEqual(case['with_load'], 12 if name.startswith('active') else 0)
            self.assertEqual(case['resume_us']['max'], 10)
            self.assertEqual(case['late_us']['median'], 19040 if name.endswith('absolute') else 9040)
            self.assertEqual(case['within_us']['74'], 0)
        self.assertFalse(report['live_scheduling_allowed'] or report['hardware_timer_changed'])

    def test_multiple_dispatches(self):
        text, _ = example()
        sample = measure(text.replace('30 30 1 1 0', '30 30 2 1 0', 1))['samples'][0]
        self.assertNotIn('wake_offset_us', sample)

    def test_bad_receipt(self):
        text, _ = example()
        for old, new in [('timer: 0 ', 'timer: 2 '), ('timer: 1 ', 'lost: 1 '),
                         ('120040', '100999'), ('120030', '120031'),
                         ('joined=1', 'joined=0'), ('loads=24', 'loads=57'),
                         ('schedule=0', 'schedule=1'), ('status=0', 'status=1')]:
            self.assertIn(old, text)
            with self.subTest(old=old), self.assertRaises(ValueError):
                measure(text.replace(old, new, 1))

    def test_wrong_workload(self):
        text, pairs = example()
        with self.assertRaises(ValueError):
            correlate(measure(text), pairs[:-1])
        pairs[0]['pre']['begin'] = 100015
        with self.assertRaises(ValueError):
            correlate(measure(text), pairs)
