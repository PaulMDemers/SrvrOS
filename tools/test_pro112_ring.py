import unittest
from pro112_ring import compare

TRACE = """pro112-ring: v=1 mode=0 served=0
pro112-ring: v=1 mode=1 served=1
pro112-pointer: v=1 rows=7 full=0
p112 3 100 50 70 119 0
p112 1 110 80 1 1 65537
p112 2 120 115 115 1 0
p112 1 160 155 2 1 2162689
p112 3 180 130 140 120 1
p112 2 190 165 165 1 1
p112 3 230 200 210 121 1
pro112-pointer: end
"""


class RingTest(unittest.TestCase):
    def test_separate_acceptance(self):
        result = compare(TRACE)
        self.assertEqual(result['inline_reports'], 1)
        baseline, active = [p['metrics'] for p in result['phases']]
        self.assertEqual(baseline['seen_to_dispatch_us']['median'], 30)
        self.assertEqual(baseline['seen_to_accept_us']['median'], 100)
        self.assertEqual(active['seen_to_dispatch_us']['median'], 5)
        self.assertEqual(active['seen_to_accept_us']['median'], 75)
        self.assertEqual(active['held_us']['median'], 65)

    def test_release_between_queued_movements(self):
        text = TRACE.replace('rows=7', 'rows=11').replace('served=1', 'served=3')
        text = text.replace('160 155 2 1 2162689', '160 155 2 1 2162945')
        text = text.replace('p112 3 180', 'p112 1 168 167 3 4 2162689\n'
                            'p112 1 174 173 4 2 2162689\np112 3 180')
        text = text.replace('p112 3 230', 'p112 2 191 169 169 4 0\n'
                            'p112 2 192 175 175 2 0\np112 3 230')
        active = compare(text)['phases'][1]['metrics']
        self.assertEqual(active['seen_to_accept_us']['count'], 3)
        self.assertEqual(active['motion_reports_per_scan']['maximum'], 1)
        with self.assertRaisesRegex(ValueError, 'conservation'):
            compare(text.replace('169 169 4', '169 169 5'))

    def test_pending_across_phase_change(self):
        result = compare(TRACE.replace('160 155', '160 95'))
        self.assertEqual(result['cross_mode_service'], 1)
        self.assertEqual(result['phases'][0]['metrics']['seen_to_dispatch_us']['count'], 2)

    def test_clamped_relative_position(self):
        text = ('deskd: display physical=2880x1800 logical=1440x900 scale=2 screenshots=logical\n'
                'pro112-desktop-ready: text=4 x=32 y=64\n' + TRACE)
        text = text.replace(' 1 65537', ' 4294967196 65537').replace('115 1 0', '115 4294967196 0')
        text = text.replace(' 1 2162689', ' 4294967295 2162689').replace('165 1 1', '165 4294967295 1')
        metrics = compare(text)['phases'][1]['metrics']
        self.assertEqual(metrics['clamped_to_next_accept_us']['maximum'], 65)
        self.assertNotIn('last_seen_in_update_us', metrics)

    def test_hub_pairs(self):
        text = ("pro112-hubpair: v=1 mode=0 transfers=2 ep0=2 hub=1 quiet=1 pairs=0\n"
                "pro112-hubpair: v=1 mode=1 transfers=3 ep0=3 hub=2 quiet=1 pairs=1\n" +
                TRACE.replace("served=", "other=3 served="))
        self.assertEqual(compare(text)['phases'][1]['ring']['pairs'], 1)
        for change in ['pairs=2', 'pairs=4']:
            with self.assertRaises(ValueError):
                compare(text.replace('pairs=1', change))

    def test_reject(self):
        for source, new in [('120 1\n', '120 0\n'), ('160 155', '160 138'),
                            ('110 80 1 1 65537', '110 80 1 1 2162689'),
                            ('mode=0 served=0', 'mode=0 served=1'), ('served=1', 'served=0')]:
            with self.assertRaises(ValueError):
                compare(TRACE.replace(source, new))
