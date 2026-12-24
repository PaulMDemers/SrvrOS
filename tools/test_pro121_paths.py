"""Replay the complete Pro update comparison without assuming either path wins."""
import unittest
from unittest.mock import patch

import pro121_flip_evidence as report

from pro121_balance_trial import balanced
from pro121_paths_trial import VERSION, boot, host_summary
from test_pro121_cache_trial import example
from test_pro121_publish import records
from test_pro121_select import EXPECTED

CHECKS = (4, 8, 11, 93, 94, 94, 0, 200, 200)


def rows(start):
    result = ['pro121-paths: complete=1 steps=378 warmup=1 pairs=20 device_reads=0 grants=0']
    for sweep in range(42):
        precise = int(sweep % 4 in (1, 2))
        for k, (lines, tiles) in enumerate(EXPECTED):
            i = 9*sweep+k
            t = start+i*100
            copied = lines if precise else tiles*64
            mark = 9 if precise else 1
            cost = 14 if precise else 20
            finish = t+mark+cost if sweep >= 2 else t+70
            result.append(f'pro121-paths: {i},{k%2},{precise},{copied},{tiles},{copied},{CHECKS[k]},'
                          f'{t},{t+mark},{finish},{t+90}')
    return result


class Paths(unittest.TestCase):
    def setUp(self):
        self.rows = rows(110)
        self.log = example().replace('begin=110 end=150', 'begin=38000 end=38100').replace(
            'pro121-cache: result=', '\n'.join(self.rows+records(51))+'\npro121-cache: result=')

    def test_end_to_end(self):
        data = balanced(self.log, paths=True)
        self.assertFalse(data['device_readbacks'] or data['gpu_visibility_verified'] or
                         data['grants'] or data['flip_allowed'])
        runs = data['measurements']
        self.assertEqual(len(runs), 378)
        self.assertEqual([r['row_checks'] for r in runs[:9]], list(CHECKS))
        self.assertEqual([r['copied_lines'] for r in runs[:9]], [64*t for _, t in EXPECTED])
        self.assertEqual([r['copied_lines'] for r in runs[9:18]], [n for n, _ in EXPECTED])
        for r in runs:
            self.assertEqual(r['update_us'], r['mark_us']+r['copy_flush_us'])
            self.assertEqual(r['flushed'], r['copied_lines'])
        for phases in data['summary'].values():
            self.assertEqual(phases['copy_flush_us']['line_wins'], 20)
            self.assertEqual(phases['update_us']['paired_deltas'], [-2]*20)
            self.assertEqual(phases['update_us']['line_wins'], 0)
            self.assertNotIn('flush_us', phases)

    def test_offline_review(self):
        cache = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7], grants=0,
                     gpu_visibility_verified=False, flip_allowed=False)
        observed = dict(balanced(self.log, paths=True), cache=cache)
        args = ('session', {}, 'release')
        receipt = {'paths': observed}
        with patch.object(report, 'paths_replay', return_value=observed):
            result = report.paths_evidence(*args, receipt)
            self.assertFalse(result['continuous_exclusion_proven'] or result['flip_allowed'])
            seq = result['paired_sequence_savings_us']
            self.assertEqual(seq['drag_reversal_catch_up']['median'], -6)
            self.assertEqual(seq['both_full_updates']['median'], -4)
            self.assertEqual(seq['script']['median'], -18)
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.paths_evidence(*args, {'balance': observed})
            with patch.dict(observed, grants=1), self.assertRaises(ValueError):
                report.paths_evidence(*args, receipt)
            drag = observed['summary']['drag']
            with patch.dict(drag, flush_us={}), self.assertRaises(ValueError):
                report.paths_evidence(*args, receipt)
            with patch.dict(drag['update_us'], paired_deltas=[0]*19), self.assertRaises(ValueError):
                report.paths_evidence(*args, receipt)

    def test_refuse(self):
        with self.assertRaises(ValueError):
            balanced(self.log)
        for old, new in [('grants=0', 'grants=1'), ('pairs=20', 'pairs=19'),
                         ('0,0,0,512,8,512,4,', '0,0,0,48,8,512,4,'),
                         ('18,0,1,48,8,48,4,', '18,0,1,48,8,512,4,'),
                         ('21,1,1,44124,767,44124,93,', '21,1,1,44124,767,44124,92,'),
                         ('24,0,1,0,0,0,0,', '24,0,0,0,0,0,0,'),
                         (',110,111,180,200', ',110,181,180,200'),
                         (',110,111,180,200', ',110,111,180,211'),
                         (self.rows[256], ''), (self.rows[-1], self.rows[-2])]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                balanced(self.log.replace(old, new, 1), paths=True)

    def test_host_scope(self):
        data = [f'host-paths: {i} {int(9 <= i%36 < 27)} 1 6 2' for i in range(378)]
        text = '\n'.join(data+['Pro12,1 private RAM PASS synthetic'])
        result = host_summary(text)
        self.assertFalse(result['grants'] or result['flip_allowed'])
        self.assertEqual(result['summary']['drag']['update_us']['ties'], 20)
        for bad in [self.log, text.replace(data[0], ''), text.replace(data[0], data[1]),
                    text.replace(' 1 6 2', ' 7 6 2'), text.replace('PASS', 'FAIL')]:
            with self.assertRaises(ValueError):
                host_summary(bad)

    def test_profile(self):
        release = '123456789abcdef0'
        cmd = boot.limine_config(release, VERSION)
        self.assertIn('srvros.pro121-select=paths srvros.pro121-cycle=auto', cmd)
        self.assertNotIn('srvros.pro121-wake', cmd)
        self.assertEqual(cmd.replace('select=paths', 'select=balanced'),
                         boot.limine_config(release, boot.PRO121_BALANCE_VERSION))


if __name__ == '__main__':
    unittest.main()
