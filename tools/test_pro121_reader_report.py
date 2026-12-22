import unittest

from pro121_reader_report import decode, verify_psr
from pro121_irq_report import decode_irq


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

    def irq_rows(self):
        return [f'pro121-irq: n={i} begin={t} end={t+1} imr=2 iir=5 isr=524288 misc_imr=0 '
                'misc_iir=524288 ier=524288 master=2151677952 status=67108864 perf=9 '
                'cmd=1048583 pin=256 msi=53253' for i, t in enumerate((10, 14, 16, 20))]

    def irq(self, rows):
        samples = [dict(begin=t, end=t+1, raw=dict(status=0x04000000)) for t in (12, 18)]
        return decode_irq(rows, 9, samples)

    def test_irq(self):
        rows = self.irq_rows()
        rows[1] = rows[1].replace('imr=2 ', 'imr=4294967295 ').replace('status=67108864', 'status=67174400')
        rows[2] = rows[2].replace('misc_imr=0', 'misc_imr=4294967295').replace('perf=9', 'perf=16777216')
        rows[3] = rows[3].replace('iir=5 ', 'iir=0 ').replace('msi=53253', 'msi=118789')
        report = self.irq(rows)
        a, b, c, d = report['snapshots']
        self.assertFalse(report['delivery_verified'])
        self.assertEqual(a['pending'], ['pre_entry', 'error'])
        self.assertEqual(a['masked'], ['post_exit'])
        self.assertTrue(a['misc_enabled'] and a['misc_level'] and a['misc_pending'])
        self.assertTrue(a['master_enabled'] and a['master_misc_pending'])
        self.assertFalse(a['msi_enabled'] or a['misc_masked'])
        self.assertIsNone(b['masked'])
        self.assertIsNone(c['misc_masked'])
        self.assertIsNone(c['perf_ms'])
        self.assertEqual(report['entry_counts'], [0, 0, 1, 0, 0, 0])
        self.assertEqual(d['pending'], [])
        self.assertTrue(d['msi_enabled'])
        self.assertEqual(report['changed'], ['imr', 'iir', 'misc_imr', 'status', 'perf', 'msi'])

    def test_psr_trace(self):
        raw = dict(imr=50529031, iir=0, isr=0, misc_imr=3153625088, misc_iir=0,
                   ier=0, master=0, status=67108864, perf=0, cmd=9437191, pin=256, msi=53253)
        result = dict(blockers=0, irq=dict(snapshots=[dict(raw=raw)] * 4))
        values = {279652: 3153625088, 411700: 50529031, 456768: 67108864}
        rows = []
        for offset in [411700, 411704, 279656, 279648, 456768, 456772, 411700, 411704] * 2:
            for off in (279652, 279660, 279040, offset, 279652, 279660, 279040):
                rows.append(f'pro121-psr-read: n={len(rows)} offset={off} value={values.get(off, 0)}')
        rows.append('pro121-psr: baseline=1 quiet=1 maps=112 unmaps=112 writes=0 grants=0')
        self.assertEqual(verify_psr(rows, result)['reads'], 112)
        for i in range(len(rows)):
            bad = rows.copy()
            bad[i] += '1'
            with self.assertRaises(ValueError):
                verify_psr(bad, result)
            with self.assertRaises(ValueError):
                verify_psr(rows[:i] + rows[i+1:], result)
        raw['iir'] = 1
        with self.assertRaises(ValueError):
            verify_psr(rows, result)

    def test_irq_refusals(self):
        rows = self.irq_rows()
        for bad in (rows[:-1], rows[::-1], rows + rows[:1]):
            with self.assertRaises(ValueError):
                self.irq(bad)
        for old, new in [('begin=14', 'begin=13'), ('end=11', 'end=12'),
                         ('begin=16', 'begin=15'), ('pin=256', 'pin=4294967295'),
                         ('iir=5 ', 'iir=4294967295 '), ('imr=2 ', 'imr=4294967296 '),
                         ('msi=53253', 'msi=0'), ('cmd=1048583', 'cmd=7')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                self.irq([r.replace(old, new) for r in rows])
        header = self.rows[0].replace('v=1', 'v=2').replace('grants=', 'blockers=0 grants=')
        with self.assertRaises(ValueError):
            decode([header, *self.rows[1:]], 9, False, irq=True)
        decode([header.replace('53', '89'), *self.rows[1:]], 9, False, irq=True)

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
