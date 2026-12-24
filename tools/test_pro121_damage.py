"""No host timings. Validate the trace, coverage and guarded damage receipt."""
import unittest
from unittest.mock import patch

import pro121_flip_evidence as report

from pro121_cache_trial import boot
from pro121_damage import FULL, STEPS, coverage, fixture, grouped
from pro121_damage_trial import HEADER, VERSION, damage
from test_pro121_cache_trial import example
from test_pro121_publish import records


def rows(start, spacing=100):
    result = [HEADER]
    for i, (lines, tiles, checks, full) in enumerate(list(coverage(fixture()))*2):
        route = 1+full if i < STEPS else 0
        copied = lines if route else tiles*64
        update = 20 if route else 22
        result.append(f'p121d: {i},{i%2},{route},{copied},{tiles},{checks},{start+i*spacing},5,{update},90')
    return result


class Damage(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.groups = fixture()
        cls.rows = rows(110)
        cls.log = example().replace('begin=110 end=150', 'begin=130000 end=130040').replace(
            'pro121-cache: result=', '\n'.join(cls.rows+records(51))+'\npro121-cache: result=')

    def test_boundaries(self):
        trace = ['pro121-rect-end: 933 0', 'pro121-shared-wait: 10000 625 0']
        for group in self.groups[:625]:
            for i, (x, y, w, h) in enumerate(group):
                trace.append(f'pro121-rect: {len(trace)-2} 0 {x} {y} {w} {h} 0 0 0 0 0 0 0 0 {len(group)-i} 0')
        raw = '\n'.join(trace)
        self.assertEqual(grouped(raw), self.groups[:625])
        for bad in [raw.replace('933 0', '933 1', 1), raw.replace('rect: 2 ', 'rect: 1 ', 1),
                    raw.replace(' 3 0\npro121-rect: 2', ' 4 0\npro121-rect: 2', 1), '\n'.join(trace[:-1])]:
            with self.assertRaises(ValueError):
                grouped(bad)

    def test_slots(self):
        self.assertEqual(list(coverage([(FULL,), ((2559, 1599, 1, 1),), ()])),
                         [(256000, 4000, 200, 1), (256000, 4000, 200, 1), (1, 1, 1, 0)])
        with self.assertRaises(ValueError):
            list(coverage([((0, 1599, 1, 2),)]))
        counts = list(coverage(self.groups))
        self.assertEqual(counts[625], (228, 10, 10, 0))
        self.assertEqual([r[0] for r in counts[626:634:2]], [230400, 243200, 255840, 256000])
        self.assertEqual([r[3] for r in counts[632:]], [0, 0, 1, 1])

    def test_totals(self):
        data = damage(self.log)
        self.assertFalse(data['device_readbacks'] or data['grants'] or data['flip_allowed'])
        self.assertEqual(len(data['measurements']), 1272)
        self.assertEqual(data['summary']['recorded']['saved_us'], 1250)
        self.assertEqual(data['summary']['recorded']['copied_bytes_saved'], 191602304)
        self.assertEqual(data['summary']['with_drain']['copied_bytes_saved'], 191628672)
        self.assertEqual(data['summary']['fragmented']['count'], 145)
        self.assertEqual(data['summary']['fragmented']['copied_bytes_saved'], 36622720)
        self.assertEqual([s['count'] for s in data['slots_with_drain']], [313, 313])
        buckets = data['selective_density_pct']
        self.assertEqual([s['count'] for s in buckets.values()], [95, 3, 69, 269, 159, 28])
        self.assertEqual(sum(s['count'] for s in buckets.values())+data['summary']['full_route']['count'], 625)
        self.assertEqual(sum(s['copied_bytes_saved'] for s in buckets.values()), 191602304)
        self.assertEqual(buckets['100']['copied_bytes_saved'], 0)
        self.assertEqual(data['synthetic']['bands_100']['copied_bytes_saved'], 0)
        self.assertEqual(data['synthetic']['stripes_95']['copied_bytes_saved'], 2*12800*64)

    def test_archived_comparison(self):
        cache = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7], grants=0,
                     gpu_visibility_verified=False, flip_allowed=False)
        observed = dict(damage(self.log), cache=cache)
        args = ('session', {}, 'release')
        receipt = {'damage': observed}
        with patch.object(report, 'damage_replay', return_value=observed):
            result = report.damage_evidence(*args, receipt)
            self.assertFalse(result['continuous_exclusion_proven'] or result['flip_allowed'])
            self.assertEqual(result['fewer_lines']['count'], 595)
            self.assertEqual(result['same_lines']['count'], 30)
            self.assertEqual(result['pressure_only']['count'], 8)
            self.assertEqual(result['pressure_only']['saved_us'], 16)
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.damage_evidence(*args, {'hybrid': observed})
            with patch.dict(observed['measurements'][636], slot=1), self.assertRaisesRegex(ValueError, 'pair'):
                report.damage_evidence(*args, receipt)
            with patch.dict(observed['summary']['recorded'], count=626), self.assertRaisesRegex(ValueError, 'coverage'):
                report.damage_evidence(*args, receipt)
            with patch.dict(observed, grants=1), self.assertRaises(ValueError):
                report.damage_evidence(*args, receipt)

    def test_refusals(self):
        for old, new in [('grants=0', 'grants=1'), ('steps=1272', 'steps=1271'), ('device_reads=0','device_reads=1'),
                         ('1,1,2,256000,', '1,1,1,256000,'), ('632,0,1,256000,', '632,0,2,256000,'),
                         ('636,0,0,256000,', '636,0,2,256000,'), ('628,0,1,243200,', '628,0,1,256000,'),
                         ('625,1,1,228,', '625,0,1,228,'), (',110,5,20,90', ',110,21,20,90'),
                         (',210,5,20,90', ',199,5,20,90'), ('begin=130000','begin=127200'),
                         (self.rows[-1], ''), (self.rows[457], self.rows[456])]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                damage(self.log.replace(old, new, 1))

    def test_recipe(self):
        rid = '0123456789abcdef'
        cmd = boot.limine_config(rid, VERSION)
        self.assertIn('srvros.pro121-select=damage srvros.pro121-cycle=auto', cmd)
        self.assertNotIn('srvros.pro121-wake', cmd)
        self.assertEqual(cmd.replace('select=damage', 'select=hybrid'),
                         boot.limine_config(rid, boot.PRO121_HYBRID_VERSION))


if __name__ == '__main__':
    unittest.main()
