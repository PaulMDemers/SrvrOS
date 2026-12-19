import unittest

from pro121_repeat import FOOTER, match_frames


class RepeatTest(unittest.TestCase):
    def setUp(self):
        lines = ['pro121-ref: 0 99 1 101', 'pro121-ref: 1 99 3000000 101',
                 'pro121-ref: 2 99 8000000 101', 'pro121-timer-end:']
        self.pairs = []
        samples = []
        for n in range(16):
            begin = 2000000+n*310000
            end = begin+7000
            lines.append(f'pro121-repeat: {n} {begin} {end}')
            self.pairs.append(dict(index=n, rect=(0, 0, 2560, 1600),
                                   pre=dict(begin=begin+50), post=dict(end=end-50)))
            at = begin if n == 0 else begin+3000
            lines.append(f'pro121-yield: {n} 1 1 {at+99} 10 0 0 0')
            samples.append(dict(graphics='framebuffer', category='uninterrupted', us=10))
        self.text = '\n'.join(lines+[FOOTER, 'pro121-cycle: requesting normal exit'])
        self.cost = dict(yields=samples, report=dict(tick=dict(active=dict(end_us=1900000),
                                                              tsc=dict(high_mhz=1, low_mhz=1))))

    def test_accounting(self):
        r = match_frames(self.text, self.cost, self.pairs)
        self.assertEqual(r['matched']['count'], 15)
        self.assertEqual(r['with_yield'], 15)
        self.assertEqual(r['outside_or_ambiguous'], 1)
        self.assertFalse(r['native_budget_changed'])
        self.assertFalse(match_frames(self.text, self.cost)['pipe_checked'])

    def test_invalid(self):
        for bad in (self.text.replace(FOOTER, ''), self.text.replace('repeat: 2 ', 'repeat: 1 '),
                    self.text.replace('2310000', '2300000')):
            with self.assertRaises(ValueError):
                match_frames(bad, self.cost)
        for pairs in (self.pairs[1:], self.pairs+self.pairs[:1],
                      [dict(self.pairs[0], rect=(0, 0, 2560, 104))]+self.pairs[1:]):
            with self.assertRaises(ValueError):
                match_frames(self.text, self.cost, pairs)
