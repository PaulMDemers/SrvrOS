import unittest
from pro112_battery import analyze, analyze_idle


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


def idle_example():
    lines = [
        'pro112-idle: dim=1 at_us=70000000 input_us=10000000',
        'pro112-idle: dim=0 at_us=191000000 input_us=190000000',
        'pro112-gt-idle: first_us=115000000 last_us=175000000 gaps=100 off_us=57000000 resume_max_us=540 pending=0',
        'pro112-wake: ok=1 writes=202 released=1 clean=1',
        'pro112-live: submitted=935 checkpoints=1870 returned=1 compared=1 retired=1 uncertain=0',
        'pro112-desktop: frames=935 moves=71 drops=1 errors=0 exit=1 clean=1',
        'pro112-motion: arms=936 latches=936',
        'pro112-s2idle-end: cycles=0 failed=0',
        'desktop-battery-source: first_ac=1 last_ac=1 changes=2',
        'desktop-battery-dim: dims=1 input_restores=1',
        'pro112-panel: restored=1 retired=1',
        'pro112-home-end: synced=1 released=1',
    ]
    for sec in range(72, 190, 2):
        start = min(sec, 115)
        delta = sec-start
        us = sec*1_000_000
        energy = ((start*10+delta*7-920)*2**14) % 2**32
        cpu = (start*5+delta*4)*25_000_000
        ua = -2_000_000 if delta == 0 else -1_750_000
        lines.append(f'pro112-drain: us={us} ua={ua} uv=12000000 cpu_us={us-20000} '
                     f'flags=3 energy={energy} shift=14 mperf={cpu} nominal=2500')
    return '\n'.join(lines)


class ProcessorTest(unittest.TestCase):
    def test_matched_dim_windows(self):
        r = analyze_idle(idle_example())
        self.assertEqual(r['held']['package_w'], 10)
        self.assertEqual(r['between_frames']['package_w'], 7)
        self.assertEqual(r['battery_reduction_w'], 3)
        self.assertEqual(r['package_reduction_w'], 3)
        self.assertEqual(r['held']['cpu0_active_percent'], 5)
        self.assertEqual(r['between_frames']['cpu0_active_percent'], 4)
        self.assertEqual(r['released_percent'], 95)

    def test_completed_drag_does_not_change_power(self):
        text = idle_example()
        self.assertEqual(analyze_idle(text), analyze_idle(text.replace('moves=71 drops=1', 'moves=0 drops=0')))

    def test_repeated_dim_then_ac(self):
        text = (idle_example().replace('dims=1', 'dims=2')
                .replace('first_us=115000000 last_us=175000000 gaps=100 off_us=57000000',
                         'intervals=2 first_us=70500000 last_us=270000000 gaps=300 off_us=135000000')
                .replace('writes=202', 'writes=602'))
        text += '\npro112-idle: dim=1 at_us=252000000 input_us=191000000'
        text += '\npro112-idle: dim=0 at_us=271000000 input_us=191000000'
        result = analyze_idle(text)
        self.assertEqual(result['intervals'], 2)
        self.assertEqual(result['dimmed']['package_w'], 10)
        self.assertNotIn('package_reduction_w', result)
        for before, after in [('intervals=2', 'intervals=1'), ('off_us=135000000', 'off_us=15000000'),
                              ('last_us=270000000', 'last_us=190000000'), ('input_restores=1', 'input_restores=2')]:
            with self.subTest(field=before), self.assertRaises(ValueError):
                analyze_idle(text.replace(before, after))

    def test_reject_incomplete_comparisons(self):
        for before, after in [('pending=0','pending=1'), ('writes=202','writes=200'),
                              ('off_us=57000000','off_us=7000000'), ('errors=0','errors=1'),
                              ('latches=936','latches=935'), ('submitted=935','submitted=934'),
                              ('cycles=0','cycles=1'), ('changes=2','changes=4'),
                              ('input_us=190000000','input_us=140000000'),
                              ('flags=3','flags=1'), ('nominal=2500','nominal=1800'),
                              ('mperf=12500000000','mperf=42')]:
            with self.subTest(field=before), self.assertRaises(ValueError):
                analyze_idle(idle_example().replace(before,after))
