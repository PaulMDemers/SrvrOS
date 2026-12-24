"""Independent selective coverage and replay rejection cases."""
import unittest
from unittest.mock import patch
import pro121_flip_evidence as report
from pro121_select_trial import VERSION, boot, coverage, selective
from test_pro121_cache_trial import example
from test_pro121_publish import records

EXPECTED = [(48, 8), (94, 12), (99, 15), (44124, 767), (46510, 784),
            (45898, 778), (0, 0), (256000, 4000), (256000, 4000)]


def updates(start):
    rows = ['pro121-select: complete=1 steps=18 device_reads=0 grants=0']
    for i, (count, tiles) in enumerate(EXPECTED*2):
        t = start+i*5
        flushed = count if i >= 9 else tiles*64
        rows.append(f'pro121-select: step={i} slot={i%9%2} lines={count} tiles={tiles} '
                    f'flushed={flushed} begin={t} marked={t+1} filled={t+2} fenced={t+3} end={t+4}')
    return rows


class Selective(unittest.TestCase):
    def setUp(self):
        self.rows = updates(110)
        self.log = example().replace('begin=110 end=150', 'begin=200 end=250').replace(
            'pro121-cache: result=', '\n'.join(self.rows+records(51))+'\npro121-cache: result=')

    def test_coverage(self):
        self.assertEqual(coverage(), EXPECTED)
        result = selective(self.log)
        self.assertTrue(result['cpu_readback'])
        self.assertFalse(result['device_readbacks'] or result['gpu_visibility_verified'] or
                         result['flip_allowed'] or result['grants'])
        runs = result['measurements']
        self.assertEqual([r['flushed'] for r in runs[:9]], [t*64 for _, t in EXPECTED])
        self.assertEqual([r['flushed'] for r in runs[9:]], [l for l, _ in EXPECTED])

    def test_offline_pairs(self):
        cache = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7], grants=0,
                     gpu_visibility_verified=False, flip_allowed=False)
        observed = dict(selective(self.log), cache=cache)
        args = ('session', {}, 'release', {'select': observed})
        runs = observed['measurements']
        runs[9].update(flush_us=2, update_us=4)
        with patch.object(report, 'select_replay', return_value=observed):
            result = report.select_evidence(*args)
            self.assertFalse(result['continuous_exclusion_proven'])
            self.assertEqual(len(result['pattern_totals']), 4)
            pairs = result['comparisons']
            self.assertEqual([p['fewer_lines'] for p in pairs], [64*t-l for l, t in EXPECTED])
            self.assertEqual(pairs[0]['tile_minus_line_flush_us'], -1)
            self.assertEqual(pairs[0]['tile_minus_line_update_us'], -1)
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.select_evidence(*args[:3], {'select': dict(observed, grants=1)})
            for obj, key, value in [
                    (observed, 'grants', 1), (observed, 'gpu_visibility_verified', True),
                    (observed, 'device_readbacks', 1), (observed, 'flip_allowed', True),
                    (observed['baseline'], 'display_policy_verified', True),
                    (cache, 'wb_pages', 8319), (runs[0], 'slot', 1), (runs[9], 'case', 'drag'),
                    (runs[9], 'policy', 'tiles'), (runs[0], 'dirty_lines', 47),
                    (runs[9], 'tiles', 7), (runs[9], 'flushed', 512),
                    (observed, 'measurements', runs[:-1])]:
                with self.subTest(key=key), patch.dict(obj, {key: value}), self.assertRaises(ValueError):
                    report.select_evidence(*args)

    def test_faults(self):
        for line in self.rows:
            for value in ['', line+'\n'+line]:
                with self.assertRaises(ValueError):
                    selective(self.log.replace(line, value))
        for old, new in [('lines=48', 'lines=47'), ('step=10 slot=1', 'step=10 slot=0'),
                         ('flushed=48 ', 'flushed=512 '), ('flushed=0 ', 'flushed=1 '),
                         ('flags_or=1', 'flags_or=3'), ('device_reads=0', 'device_reads=1'),
                         ('begin=110', 'begin=107'), ('marked=111', 'marked=113'),
                         ('end=199', 'end=201'), ('end=114', 'end=116'),
                         ('grants=0', 'grants=1'), ('primary=4000', 'primary=3999')]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                selective(self.log.replace(old, new, 1))

    def test_recipe(self):
        cmd = boot.limine_config('0123456789abcdef', VERSION)
        self.assertIn('srvros.pro121-publish=cpu srvros.pro121-select=lines srvros.pro121-cycle=auto', cmd)
        self.assertNotIn('srvros.pro121-wake', cmd)
        self.assertEqual(cmd.replace(' srvros.pro121-select=lines', ''),
                         boot.limine_config('0123456789abcdef', boot.PRO121_PUBLISH_VERSION))


if __name__ == '__main__':
    unittest.main()
