import unittest

from pro112_pointer import analyze, xy


TRACE = """pro112-pointer: v=1 rows=5 full=0
p112 1 20 0 0 0 1
p112 1 40 25 4294967295 4294967294 65537
p112 2 48 41 44 4294967294 0
p112 3 80 50 60 3 0
p112 1 95 0 0 0 0
pro112-pointer: end
"""


class PointerTest(unittest.TestCase):
    def test_signed(self):
        self.assertEqual(xy(0x80000000ffffffff), (-2147483648, -1))

    def test_stages(self):
        report = analyze(TRACE)
        self.assertEqual(report['observed'], 1)
        self.assertEqual(report['lifts'], 1)
        self.assertEqual(report['largest_steps'][0]['motion'], [0, -2])
        self.assertEqual(report['largest_steps'][0]['raw'], [0, -1])
        self.assertEqual(report['distinct_enqueue_times'], 1)
        for key, value in [('head_to_dispatch', 15), ('single_gap', 20),
                           ('oldest_to_scan', 7), ('latest_to_scan', 4),
                           ('oldest_to_accept', 39), ('arm_to_accept', 20),
                           ('entry_to_arm', 10), ('scan_to_entry', 2)]:
            self.assertEqual(report['stats'][key+'_us']['median'], value)

    def test_clipped(self):
        report = analyze(TRACE.split('p112 3')[0].replace('5 full=0', '3 full=1') +
                         'pro112-pointer: end')
        self.assertTrue(report['full'])
        self.assertEqual(report['unmatched'], 1)

    def test_combined(self):
        trace = TRACE.replace('rows=5', 'rows=6').replace(
            'p112 2 48 41 44 4294967294 0',
            'p112 1 43 0 0 4294967196 65537\np112 2 48 41 44 4294967194 1')
        result = analyze(trace)
        self.assertEqual(result['combined_over_60px'], 1)
        self.assertEqual(result['largest_batches'][0]['motion'], (0, -102))
        self.assertEqual(result['stats']['held_to_accept_us']['median'], 39)
        self.assertEqual(analyze(trace.replace('7194', '7195'))['sum_mismatches'], 1)

    def test_invalid(self):
        for source, new in [('rows=5', 'rows=6'), ('end', ''), ('40 25', '40 41'),
                            ('48 41', '48 46'), ('80 50', '80 45'), ('95', '70')]:
            with self.assertRaises(ValueError):
                analyze(TRACE.replace(source, new))
