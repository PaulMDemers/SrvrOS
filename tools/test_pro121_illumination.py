import unittest

import hardware_boot as boot
from pro121_illumination import baseline, illumination


def capture():
    lines = []
    for g in range(1, 7):
        lines.append(f'pro121-power: generation={g} accepted=1')
        if g == 1:
            lines.append('pro121-light: generation=1 key=LKSB state=2 size=2 type=0x7b6c6b62 flags=0x40 valid=0 raw=0 word2=0 word4=0 word6=0 word8=0 us=0 error=0')
        elif not g % 2:
            level = {2:218, 4:24, 6:200}[g]
            lines.append(f'pro121-light: generation={g} key=ALV0 state=2 size=10 type=0x7b616c76 flags=0x80 valid=1 raw=0 word2={level} word4=0 word6=1 word8=0 us={g}000000 error=0')
    return '\n'.join(lines + ['pro121-power: quiesced=1'])


class LightingTests(unittest.TestCase):
    def test_opt_in(self):
        def config(profile):
            return boot.limine_config('a'*16, f'ram-usb-v1-pro121-{profile}-desktop-12345678')
        self.assertEqual(config('illumination'), config('wifi-engines').replace(
            'srvros.bcm43602-dma=engines', 'srvros.bcm43602-dma=engines srvros.pro121-illumination=read-only srvros.power=read-only'))
        with self.assertRaises(ValueError):
            boot.stage(pro121_private=True, pro121_illumination=True, desktop_volume='12345678')

    def test_raw(self):
        samples = illumination(capture())['ambient']
        self.assertEqual([s['words'][0] for s in samples], [218,24,200])
        for old, new in [('quiesced=1','quiesced=0'), ('generation=4 key','generation=2 key'),
                         ('state=2','state=3'), ('size=10','size=6'), ('word6=1','word6=4'),
                         ('flags=0x40','flags=0x80'), ('valid=1','valid=0'),
                         ('us=4000000','us=2000000')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                illumination(capture().replace(old, new))

    def test_intervals(self):
        text = ('workspace-scheduler: sampled_ticks=46 idle_ticks=5 switches=150 monotonic_us=5495588\n'
                'workspace-scheduler: sampled_ticks=1046 idle_ticks=994 switches=4745 monotonic_us=15489665\n')
        text += ('workspace-devices: power_state=2 flags=3 package_mw=3200 active_mhz=1200 '
                 'sample_us=15000000 interval_us=1000000 monotonic_us=15489665\n')
        self.assertEqual(baseline(text)[0]['package_mw'], 3200)
        self.assertNotIn('package_mw', baseline(text.replace('flags=3','flags=7'))[0])
        self.assertEqual(baseline(text)[0]['idle_tick_pct'], 98.9)
        with self.assertRaises(ValueError):
            baseline(text.replace('994','1994'))


if __name__ == '__main__':
    unittest.main()
