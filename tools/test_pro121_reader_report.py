import unittest

from pro121_reader_report import decode


class Readers(unittest.TestCase):
    def setUp(self):
        self.rows = ['pro121-readers: v=1 samples=2 guards=3 maps=53 unmaps=53 complete=1 grants=0']
        for n in range(2):
            self.rows.append(f'pro121-readers: n={n} begin={10+n*2} end={11+n*2} vga=2147494144 '
                             'fbc=0 status2=0 ddi=2181103622 psr=1048577 status=67108864 trans=3221225472')

    def test_drift_preserved(self):
        result = decode(self.rows, 9, False)
        self.assertFalse(result['changed'])
        for sample in result['samples']:
            self.assertTrue(sample['recorded_psr'] and sample['pro_route'] and sample['vga_disabled'])
            self.assertFalse(sample['psr_state'] or sample['psr_enabled'] or sample['fbc_enabled'])
        self.rows[-1] = self.rows[-1].replace('status2=0', 'status2=17').replace('status=67108864', 'status=536870912')
        result = decode(self.rows, 9, False)
        self.assertEqual(result['changed'], ['status2', 'status'])
        self.assertEqual(result['samples'][1]['psr_state'], 1)
        self.assertEqual(result['samples'][1]['fbc_segments'], 17)

    def test_verdict(self):
        self.assertTrue(decode(self.rows, 9, False)['profile_match'])
        self.rows[0] = self.rows[0].replace('v=1', 'v=2')
        with self.assertRaises(ValueError):
            decode(self.rows, 9, False)
        self.rows[0] = self.rows[0].replace('grants=', 'blockers=0 grants=')
        self.assertTrue(decode(self.rows, 9, False)['profile_match'])
        self.rows[1] = self.rows[1].replace('status2=0', 'status2=1')
        with self.assertRaises(ValueError):
            decode(self.rows, 9, False)
        self.rows[0] = self.rows[0].replace('blockers=0', 'blockers=132')
        result = decode(self.rows, 9, False)
        self.assertEqual(result['mismatches'], ['status2'])
        self.assertFalse(result['profile_match'])
        self.rows[2] = self.rows[2].replace('status2=0', 'status2=1')
        self.rows[0] = self.rows[0].replace('blockers=132', 'blockers=4')
        self.assertEqual(decode(self.rows, 9, False)['blockers'], 4)

    def test_reject(self):
        for old, new in [('n=1 ', 'n=0 '), ('unmaps=53', 'unmaps=52'), ('complete=1', 'complete=0'),
                         ('begin=12', 'begin=11'), ('vga=2147494144', 'vga=4294967295'),
                         ('status2=0 ', ''), ('grants=0', 'grants=1')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                decode([line.replace(old, new) for line in self.rows], 9, False)
        for rows in [self.rows[:-1], self.rows+self.rows[-1:], self.rows[::-1]]:
            with self.assertRaises(ValueError):
                decode(rows, 9, False)
        with self.assertRaises(ValueError):
            decode(self.rows, 9, True)


if __name__ == '__main__':
    unittest.main()
