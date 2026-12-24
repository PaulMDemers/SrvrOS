"""Balanced flush experiment, including order bias and malformed receipts."""
import unittest
from unittest.mock import patch

import pro121_flip_evidence as report

from pro121_balance_trial import VERSION, balanced, boot, compare, distribution
from pro121_select_trial import selective
from test_pro121_cache_trial import example
from test_pro121_publish import records
from test_pro121_select import EXPECTED


def rows(start):
    result = ['pro121-balance: complete=1 steps=378 warmup=1 pairs=20 device_reads=0 grants=0']
    for pair in range(21):
        for precise in ((1, 0) if pair % 2 else (0, 1)):
            for k, (count, tiles) in enumerate(EXPECTED):
                i = len(result)-1
                t = start+i*100
                flushed = count if precise else 64*tiles
                # Warm-up outlier, then a 1 us second-position penalty.
                cost = 60 if not pair else (10 if precise else 14) + (i//9%2)
                result.append(f'pro121-balance: {i},{k%2},{precise},{count},{tiles},{flushed},'
                              f'{t},{t+2},{t+7},{t+7+cost},{t+90}')
    return result


class Balance(unittest.TestCase):
    def setUp(self):
        self.rows = rows(110)
        self.log = example().replace('begin=110 end=150', 'begin=38000 end=38100').replace(
            'pro121-cache: result=', '\n'.join(self.rows+records(51))+'\npro121-cache: result=')

    def test_summary(self):
        result = balanced(self.log)
        self.assertEqual(len(result['measurements']), 378)
        self.assertTrue(result['cpu_readback'])
        self.assertFalse(result['device_readbacks'] or result['grants'] or
                         result['flip_allowed'] or result['gpu_visibility_verified'])
        self.assertEqual(len(result['summary']), 9)
        for phases in result['summary'].values():
            flush = phases['flush_us']
            self.assertEqual(flush['tiles'], dict(min=14, median=14.5, p95=15, max=15))
            self.assertEqual(flush['lines_first_median'], 5)
            self.assertEqual(flush['tiles_first_median'], 3)
            self.assertEqual(flush['tile_minus_line']['median'], 4)
            self.assertEqual(flush['line_wins'], 20)
            self.assertEqual(phases['update_us']['paired_deltas'], [5, 3]*10)
            self.assertEqual(phases['mark_us']['ties'], 20)
        self.assertEqual(distribution(range(20))['p95'], 18)
        samples = result['measurements'][::9]
        with self.assertRaises(ValueError):
            compare(samples[:-1])
        samples[1]['flush_us'] = 1000  # Still warm-up
        samples[2]['flush_us'] = 100
        self.assertEqual(compare(samples)['flush_us']['tile_minus_line']['min'], -85)

    def test_offline_review(self):
        cache = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7], grants=0,
                     gpu_visibility_verified=False, flip_allowed=False)
        observed = dict(balanced(self.log), cache=cache)
        args = ('session', {}, 'release')
        with patch.object(report, 'balance_replay', return_value=observed):
            receipt = {'balance': observed}
            result = report.balance_evidence(*args, receipt)
            self.assertFalse(result['continuous_exclusion_proven'])
            self.assertEqual(len(result['pattern_totals']), 4)
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.balance_evidence(*args, {'balance': dict(observed, summary={})})
            for key, value in [('warmup_pairs', 0), ('measured_pairs', 19), ('summary', {}),
                               ('measurements', observed['measurements'][:-1]), ('device_readbacks', 1),
                               ('gpu_visibility_verified', True), ('grants', 1), ('flip_allowed', True)]:
                with self.subTest(key=key), patch.dict(observed, {key: value}), self.assertRaises(ValueError):
                    report.balance_evidence(*args, receipt)

    def test_reject(self):
        with self.assertRaises(ValueError):
            selective(self.log)
        for i in (0, 1, 18, 19, 255, 378):
            for replacement in ('', self.rows[i]+'\n'+self.rows[i]):
                with self.subTest(i=i), self.assertRaises(ValueError):
                    balanced(self.log.replace(self.rows[i], replacement))
        for old, new in [('warmup=1', 'warmup=0'), ('grants=0', 'grants=1'),
                         ('device_reads=0', 'device_reads=1'), ('18,0,1,48', '18,0,0,48'),
                         ('18,0,1,48', '18,1,1,48'),
                         ('24,0,1,0,0,0,', '24,0,0,0,0,0,'),
                         ('377,0,1,256000,4000,256000,', '377,0,0,256000,4000,256000,'), ('18,0,1,48,8,48,', '18,0,1,48,8,512,'),
                         (',110,112,117,', ',108,112,117,'), (',110,112,117,', ',110,118,117,'),
                         (',210,212,217,', ',199,212,217,'), ('begin=38000', 'begin=37899'),
                         ('flags_and=1', 'flags_and=3')]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                balanced(self.log.replace(old, new, 1))

    def test_separate_recipe(self):
        release = '123456789abcdef0'
        cmd = boot.limine_config(release, VERSION)
        self.assertIn('srvros.pro121-select=balanced srvros.pro121-cycle=auto', cmd)
        self.assertEqual(cmd.replace('select=balanced', 'select=lines'),
                         boot.limine_config(release, boot.PRO121_SELECT_VERSION))
        self.assertNotIn('srvros.pro121-wake', cmd)


if __name__ == '__main__':
    unittest.main()
