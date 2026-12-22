import unittest

from pro121_routing_report import decode, windows, LAYOUT, aperture_candidates


class Routing(unittest.TestCase):
    def test_limits(self):
        raw = {28: 0x3111, 32: 0xc000c000, 36: 0xc001c001, 40: 1, 44: 1,
               48: 0x00010001, 4: 3}
        result = windows(raw, 0x3000)
        self.assertEqual(result['io'], dict(base=0x11000, limit=0x13fff, enabled=True, overlaps=False))
        self.assertTrue(result['memory']['overlaps'])
        self.assertEqual(result['prefetch']['base'], 0x1c0000000)
        self.assertEqual(result['prefetch']['limit'], 0x1c00fffff)
        self.assertFalse(result['prefetch']['overlaps'])
        raw.update({28: 0x3030, 32: 0xfff0, 4: 0})
        self.assertTrue(windows(raw, 0x3000)['io']['overlaps'])
        self.assertFalse(windows(raw, 0x3000)['io']['enabled'])
        self.assertFalse(windows(raw, 0x3000)['memory']['enabled'])
        for off in (28, 32, 36):
            with self.assertRaises(ValueError):
                windows({**raw, off: 1}, 0x3000)

    def setUp(self):
        self.lines = []
        self.irq = [dict(begin=20), dict(end=40)]
        for n in range(2):
            t = 10 + n*40
            self.lines.append(f'pro121-route: n={n} begin={t} end={t+1} reads=81')
            for dev, offsets in LAYOUT.items():
                row = {0: (0x9c90 + 2*(dev-224)) << 16 | 0x8086, 8: 0x06040000,
                       12: 65536, 4: 7, 28: 0xf0, 32: 0xfff0, 36: 0xfff0}
                if dev == 0:
                    row = {0: 0x16048086, 8: 0x06000009, 0xbc: 0x94000001, 0x54: 0x11, 0x60: 0xe0000001}
                if dev == 16:
                    row = {0: 0x162b8086, 8: 0x03000009, 4: 7, 16: 0xc0000004,
                           24: 0xb000000c, 32: 0x3001}
                for off in offsets:
                    self.lines.append(f'pro121-route-word: devfn={dev} off={off} value={row.get(off,0)}')
        self.lines.append('pro121-route: v=1 fixture=0 complete=1 writes=0 grants=0')

    def test_capture(self):
        result = decode(self.lines, 9, self.irq, False)
        self.assertFalse(result['changed'] or result['upstream_verified'] or result['grants'])
        self.assertEqual(result['snapshots'][0]['data_port'], 0x3004)
        self.lines[103] = self.lines[103].replace('12289', '16385')
        drift = decode(self.lines, 9, self.irq, False)
        self.assertEqual(drift['changed'], [(16, 32)])
        self.assertFalse(drift['upstream']['dmi_address_conditions_match'])

    def test_upstream(self):
        self.assertEqual(aperture_candidates(0xb0000000), [128, 256])
        self.assertEqual(aperture_candidates(0x88000000), [128])
        self.assertEqual(aperture_candidates(0x80000000), [128, 256, 512, 1024, 2048])
        self.assertFalse(aperture_candidates(0))
        self.assertFalse(aperture_candidates(1 << 39))
        report = decode(self.lines, 9, self.irq, False)['upstream']
        self.assertTrue(report['dmi_address_conditions_match'])
        self.assertEqual(report['candidate_ends'], [0xb8000000, 0xc0000000])
        self.assertEqual(report['psr_bytes'], [0xc0064834, 0xc006483c])
        self.assertEqual(report['index_data_bytes'], [0x3000, 0x3008])
        for key in ('msac_observed', 'firmware_excluded', 'internal_agents_excluded', 'grants'):
            self.assertFalse(report[key])
        for dev, off, value in [(0, 0xbc, 0x94000000), (0, 0xbc, 0xd0000001),
                                (0, 0x54, 0x19), (0, 0x60, 0xc0000001),
                                (224, 32, 0xc000c000), (224, 28, 0x3030)]:
            prefix = f'pro121-route-word: devfn={dev} off={off} value='
            altered = [prefix + str(value) if s.startswith(prefix) else s for s in self.lines]
            self.assertFalse(decode(altered, 9, self.irq, False)['upstream']['dmi_address_conditions_match'])
        self.lines[-1] = self.lines[-1].replace('fixture=0', 'fixture=1')
        self.assertFalse(decode(self.lines, 9, self.irq, True)['upstream']['dmi_address_conditions_match'])

    def test_refusals(self):
        for i in range(len(self.lines)):
            with self.assertRaises(ValueError):
                decode(self.lines[:i]+self.lines[i+1:], 9, self.irq, False)
        for i in (1, 2, 3, 12, 21, 22, 23, 24, 83, 103):
            bad = self.lines.copy()
            bad[i] = bad[i].split('value=')[0]+'value=4294967295'
            with self.assertRaises(ValueError):
                decode(bad, 9, self.irq, False)
        with self.assertRaises(ValueError):
            decode(self.lines, 9, self.irq, True)
        with self.assertRaises(ValueError):
            decode(self.lines, 10, self.irq, False)


if __name__ == '__main__':
    unittest.main()
