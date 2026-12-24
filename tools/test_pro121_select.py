"""Independent selective coverage and replay rejection cases."""
import unittest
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
