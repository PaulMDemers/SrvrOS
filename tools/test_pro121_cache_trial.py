"""The passive cache profile must fail closed independently of hardware."""
import unittest

from pro121_cache_trial import VERSION, boot, checkpoints


def example():
    lines = []
    for n in range(2):
        lines.extend([f'pro121-private: checkpoint={n} passes=2 maps=4136 retained=0 hits=0',
                      f'pro121-cache: checkpoint={n} signature=198356 bits=39 '
                      f'pat={0x0007040600070406} mtrrs=8 begin={10+n*100} end={50+n*100}'])
        for i in range(6):
            pages = (1400, 1400, 1360)[i % 3]
            lines.append(f'pro121-cache: run={i} pages={pages} leaves=4 sizes=3 nx=0 '
                         'index=0 checks=1 wb=1 unique=1')
        lines.extend(['pro121-cache: complete=1 runs=6 absent_groups=3 pages=37 strict=136 '
                      'effective=255 writes=0 grant=0',
                      f'pro121-scan-end: checkpoint={n} views=1 completed={1+n} phase={3+3*n} ok=1'])
    lines.extend(['pro121-private: phase=6 reason=0 created=6',
                  'pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0'])
    return '\n'.join(lines)


class TestCache(unittest.TestCase):
    def test_offline(self):
        result = checkpoints(example())
        self.assertEqual(result['strict_uc_indices'], [3, 7])
        self.assertEqual(result['absent_table_pages'] + result['absent_controls'], 37)
        self.assertFalse(result['gpu_visibility_verified'] or result['flip_allowed'] or result['grants'])

    def test_corruption(self):
        text = example()
        for key, change in [('unique=1', 'unique=0'), ('index=0', 'index=2'), ('nx=0', 'nx=1'),
                            ('strict=136', 'strict=204'), ('pages=37', 'pages=38'),
                            ('pages=1360', 'pages=1200'), ('absent_groups=3', 'absent_groups=2'),
                            ('grant=0', 'grant=1'), ('begin=110', 'begin=40'), ('end=50', 'end=300000'),
                            ('sealed=1', 'sealed=0'), ('ring=1', 'ring=0'), ('wake=0', 'wake=1'),
                            ('views=1', 'views=0'), ('run=4', 'run=5'), ('writes=0', 'writes=1')]:
            self.assertIn(key, text)
            with self.subTest(key=key), self.assertRaises(ValueError):
                checkpoints(text.replace(key, change, 1))
        for line in text.splitlines():
            with self.assertRaises(ValueError):
                checkpoints(text.replace(line, '', 1))
            with self.assertRaises(ValueError):
                checkpoints(text+'\n'+line)

    def test_recipe(self):
        other = 'ram-usb-v1-pro121-auto-desktop-8adf57e0'
        release = '0123456789abcdef'
        cache = boot.limine_config(release, VERSION)
        self.assertEqual(cache.count('srvros.pro121-cache=inventory'), 1)
        self.assertNotIn('srvros.pro121-wake=', cache)
        self.assertEqual(cache.replace('srvros.pro121-cache=inventory', 'srvros.pro121-wake=cooperative-efi'),
                         boot.limine_config(release, other))


if __name__ == '__main__':
    unittest.main()
