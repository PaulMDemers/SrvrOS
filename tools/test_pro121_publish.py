"""Exercise the offline CPU publication receipt without physical hardware."""
import unittest
from unittest.mock import patch
import pro121_flip_evidence as report
from pro121_publish_trial import publication, boot, VERSION
from test_pro121_cache_trial import example


def records(start):
    rows = ['pro121-publish: complete=1 runs=12 primary=4000 flags_and=1 flags_or=1 line=64 device_reads=0 grants=0']
    for i in range(12):
        n, phase = divmod(i, 2)
        pixels, pad = (1228800, 163840) if n % 3 == 2 else (1433600, 0)
        t = start + i*5
        rows.append(f'pro121-publish: band={n} pass={phase} lines={(pixels+pad)//16} pixels={pixels} '
                    f'padding={pad} begin={t} filled={t+1} flushed={t+2} end={t+3}')
    return rows


class Publish(unittest.TestCase):
    def setUp(self):
        self.rows = records(51)
        self.log = example().replace('pro121-cache: result=', '\n'.join(self.rows)+'\npro121-cache: result=')

    def test_both_patterns(self):
        result = publication(self.log)
        self.assertTrue(result['cpu_readback'])
        self.assertFalse(result['device_readbacks'] or result['display_policy_verified'] or
                         result['gpu_visibility_verified'] or result['grants'] or result['flip_allowed'])
        for slot in range(2):
            for gen in range(2):
                rows = [t for t in result['tests'] if t['slot'] == slot and t['generation'] == gen]
                self.assertEqual([sum(t[k] for t in rows) for k in ('pixels','padding_words','lines')],
                                 [4096000, 163840, 266240])

    def test_pinned_review(self):
        observed = publication(self.log)
        observed['cache'] = dict(wb_pages=8320, strict_uc_indices=[3, 6, 7],
                                 gpu_visibility_verified=False, grants=0, flip_allowed=False)
        args = ('boot', {}, 'release', {'publish': observed})
        with patch.object(report, 'publish_replay', return_value=observed):
            result = report.publish_evidence(*args)
            self.assertFalse(result['continuous_exclusion_proven'])
            totals = result['pattern_totals']
            self.assertEqual([(t['slot'], t['generation']) for t in totals], [(0, 0), (0, 1), (1, 0), (1, 1)])
            self.assertTrue(all(t['lines'] == 266240 and t['flush_us'] == 3 for t in totals))
            with self.assertRaisesRegex(ValueError, 'receipt'):
                report.publish_evidence(*args[:3], {})
            for key, value in [('primary_flags_and', 0), ('primary_flags_or', 9), ('cpu_readback', False),
                               ('device_readbacks', 1), ('display_policy_verified', True),
                               ('gpu_visibility_verified', True), ('grants', 1), ('flip_allowed', True)]:
                with self.subTest(key=key), patch.dict(observed, {key: value}), self.assertRaisesRegex(
                        ValueError, 'publication contract'):
                    report.publish_evidence(*args)
            for key in ('slot', 'generation', 'lines', 'pixels', 'padding_words'):
                with self.subTest(key=key), patch.dict(observed['tests'][-1], {key: 0}), self.assertRaises(
                        ValueError):
                    report.publish_evidence(*args)

    def test_refusal(self):
        for line in self.rows:
            for replacement in ['', line+'\n'+line]:
                with self.assertRaises(ValueError):
                    publication(self.log.replace(line, replacement))
        for old, new in [('end=109','end=111'), ('begin=51','begin=49'), ('filled=52','filled=53'),
                         ('begin=56','begin=53'), ('padding=163840','padding=0'), ('lines=89600','lines=89599'),
                         ('flags_and=1','flags_and=0'), ('flags_or=1','flags_or=4097'),
                         ('pass=1','pass=0'), ('device_reads=0','device_reads=1'), ('grants=0','grants=1')]:
            self.assertIn(old, self.log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                publication(self.log.replace(old,new,1))

    def test_separate_recipe(self):
        recipe = boot.limine_config('0123456789abcdef', VERSION)
        self.assertIn('srvros.pro121-cache=inventory srvros.pro121-publish=cpu srvros.pro121-cycle=auto', recipe)
        self.assertNotIn('srvros.pro121-wake', recipe)
        self.assertEqual(recipe.replace(' srvros.pro121-publish=cpu',''),
                         boot.limine_config('0123456789abcdef', boot.PRO121_CACHE_VERSION))


if __name__ == '__main__':
    unittest.main()
