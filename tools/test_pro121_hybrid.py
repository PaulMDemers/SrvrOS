"""Require the exact dispatch decision even where both routes copy equal amounts."""
import unittest
from unittest.mock import patch

import pro121_flip_evidence as report

from pro121_balance_trial import balanced
from pro121_hybrid_trial import VERSION, boot, hybrid
from test_pro121_cache_trial import example
from test_pro121_paths import rows as paths_rows
from test_pro121_publish import records


def rows(start):
    result = []
    for row in paths_rows(start):
        row = row.replace('pro121-paths:', 'pro121-hybrid:').replace('steps=378', 'steps=384')
        result.append(row.replace(',1,256000,4000,256000,', ',2,256000,4000,256000,'))
    for i, (route, n, tiles, checks) in enumerate([
            (1, 48, 8, 4), (2, 256000, 4000, 200), (2, 256000, 4000, 200),
            (1, 1, 1, 1), (2, 256000, 4000, 200), (2, 256000, 4000, 200)], 378):
        t = start+i*100
        result.append(f'pro121-hybrid: {i},{i%2},{route},{n},{tiles},{n},{checks},{t},{t+5},{t+20},{t+90}')
    return result


class Hybrid(unittest.TestCase):
    def setUp(self):
        self.rows = rows(110)
        self.log = example().replace('begin=110 end=150', 'begin=39000 end=39100').replace(
            'pro121-cache: result=', '\n'.join(self.rows+records(51))+'\npro121-cache: result=')

    def test_split(self):
        data = hybrid(self.log)
        self.assertFalse(data['device_readbacks'] or data['grants'] or
                         data['gpu_visibility_verified'] or data['flip_allowed'])
        self.assertEqual(len(data['measurements']), 378)
        self.assertEqual([r['route'] for r in data['transitions']],
                         ['selective', 'full', 'full', 'selective', 'full', 'full'])
        self.assertEqual(data['transitions'][3]['copied_lines'], 1)
        for item in data['summary'].values():
            self.assertEqual(item['update_us']['paired_deltas'], [-2]*20)
            self.assertEqual(item['update_us']['hybrid_wins'], 0)
            self.assertEqual(item['copy_flush_us']['hybrid_wins'], 20)
            self.assertEqual(item['mark_us']['tile_minus_hybrid']['median'], -8)

    def test_offline_hybrid(self):
        cache = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7], grants=0,
                     gpu_visibility_verified=False, flip_allowed=False)
        observed = dict(hybrid(self.log), cache=cache)
        args = ('session', {}, 'release')
        receipt = {'hybrid': observed}
        with patch.object(report, 'hybrid_replay', return_value=observed):
            result = report.hybrid_evidence(*args, receipt)
            self.assertFalse(result['continuous_exclusion_proven'] or result['flip_allowed'])
            totals = result['paired_sequence_savings_us']
            self.assertEqual(totals['drag_reversal_catch_up']['median'], -6)
            self.assertEqual(totals['both_full_updates']['median'], -4)
            self.assertEqual(totals['script']['median'], -18)
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.hybrid_evidence(*args, {'paths': observed})
            with patch.dict(observed['transitions'][3], copied_lines=64), self.assertRaisesRegex(
                    ValueError, 'transitions'):
                report.hybrid_evidence(*args, receipt)
            with patch.dict(observed, flip_allowed=True), self.assertRaises(ValueError):
                report.hybrid_evidence(*args, receipt)

    def test_faults(self):
        with self.assertRaises(ValueError):
            balanced(self.log, paths=True)
        for old, new in [('grants=0', 'grants=1'), ('steps=384', 'steps=378'), ('device_reads=0', 'device_reads=1'),
                         ('16,1,2,256000,', '16,1,1,256000,'), ('17,0,2,256000,', '17,0,0,256000,'),
                         ('9,0,1,48,8,48,4,', '9,0,1,48,8,512,4,'), ('21,1,1,44124,', '21,1,2,44124,'),
                         ('380,0,2,256000,', '380,0,1,256000,'), ('381,1,1,1,1,1,1,', '381,1,2,1,1,1,1,'),
                         ('383,1,2,', '383,0,2,'), ('begin=39000', 'begin=38499'),
                         (self.rows[-1], ''), (self.rows[-3], self.rows[-2]),
                         (self.rows[-4], self.rows[-4]+'\n'+self.rows[-4])]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                hybrid(self.log.replace(old, new, 1))

    def test_recipe(self):
        release = '123456789abcdef0'
        cmd = boot.limine_config(release, VERSION)
        self.assertIn('srvros.pro121-select=hybrid srvros.pro121-cycle=auto', cmd)
        self.assertNotIn('srvros.pro121-wake', cmd)
        self.assertEqual(cmd.replace('select=hybrid', 'select=paths'),
                         boot.limine_config(release, boot.PRO121_PATHS_VERSION))


if __name__ == '__main__':
    unittest.main()
