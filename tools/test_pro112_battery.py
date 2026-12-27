import unittest
from pro112_battery import analyze


def example():
    lines = ['pro112-idle: dim=1 at_us=70000000 input_us=10000000',
             'pro112-idle: dim=0 at_us=115000000 input_us=114900000']
    for sec in range(30, 114, 2):
        us = sec*1_000_000
        ua = -1_500_000 if sec < 70 else -1_250_000
        # Two 8 W package intervals with a wrap inside the first window.
        counter = ((sec-50)*8*2**14) % 2**32
        lines.append(f'pro112-drain: us={us} ua={ua} uv=12000000 uah=5400000 soc=75 '
                     f'cpu_us={us-10000} flags=3 energy={counter} shift=14 mhz=2500')
    return '\n'.join(lines)


class BatteryTest(unittest.TestCase):
    def test_power(self):
        r = analyze(example())
        self.assertEqual(r['selected']['battery_w'], 18)
        self.assertEqual(r['dimmed']['battery_w'], 15)
        self.assertEqual(r['observed_difference_w'], 3)
        self.assertEqual(r['selected']['package_w'], 8)
        self.assertEqual(r['dimmed']['package_w'], 8)

    def test_unavailable_package(self):
        r = analyze(example().replace('flags=3', 'flags=4'))
        self.assertIsNone(r['dimmed']['package_w'])
        self.assertEqual(r['selected']['battery_w'], 18)

    def test_missing_input_or_short_window(self):
        for marker in ('10000000', '80000000'):
            with self.assertRaises(ValueError):
                analyze(example().replace('input_us=114900000', 'input_us='+marker))

    def test_gap_or_charging(self):
        lines = example().splitlines()
        with self.assertRaises(ValueError):
            analyze('\n'.join(lines[:10]+lines[13:]))
        with self.assertRaises(ValueError):
            analyze(example().replace('ua=-', 'ua='))
