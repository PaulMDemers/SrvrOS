import unittest
from pro112_cpu import analyze
from test_pro112_battery import idle_example


def example():
    lines = [s for s in idle_example().splitlines() if not s.startswith(
        ('pro112-idle:', 'pro112-gt-idle:', 'pro112-drain:', 'pro112-wake:'))]
    lines += [
        'pro112-idle: dim=1 at_us=70000020 input_us=5000000',
        'pro112-idle: dim=0 at_us=220000000 input_us=219999900',
        'pro112-gt-idle: first_us=70500000 last_us=219900000 gaps=300 off_us=145000000 pending=0 intervals=1',
        'pro112-wake: ok=1 writes=602 released=1 clean=1',
        'pro112-cpu: fault=0 count=5 original=9472 target=3072 final=9472 misc=327680 limit=7 c3=3500 c6=3499 max3=9999 max6=10002',
    ]
    for t in range(70, 220, 2):
        lines.append(f'pro112-drain: us={t*10**6} ua=-1500000 uv=12000000 cpu_us={t*10**6} '
                     f'flags=3 energy={t*8*2**14} shift=14')
    tsc = a = m = c3 = c6 = 0
    energy = 2**32 - 100
    for i in range(5):
        ctl = 9472 if i < 2 else 3072
        lines.append(f'pro112-cpu-point: i={i} us={70_000_000+i*35_000_000} tsc={tsc} '
                     f'aperf={a} mperf={m} energy={energy} c3={c3} c6={c6} c7=0 pc3=0 pc6=0 ctl={ctl}')
        delta = 35_000_000*2500
        tsc += delta
        m += delta//10
        a += 3_500_000*(3400 if i == 0 else 1200)
        c3 += delta//2 if i == 2 else 0
        c6 += delta*7//10 if i == 3 else 0
        energy = (energy+35*(10-i)*2**14) % 2**32
    return '\n'.join(lines)


class CpuPolicyTest(unittest.TestCase):
    def test_measurements(self):
        p = analyze(example())['phases']
        self.assertEqual([s['package_w'] for s in p.values()], [10, 9, 8, 7])
        self.assertEqual([s['active_mhz'] for s in p.values()], [3400, 1200, 1200, 1200])
        self.assertEqual(p['scaled_c3']['residency_pct']['c3'], 50)
        self.assertEqual(p['scaled_c6']['residency_pct']['c6'], 70)
        self.assertEqual(p['scaled_c6']['residency_pct']['pc6'], 0)
        self.assertEqual(p['scaled_hlt']['cpu0_active_pct'], 10)
        self.assertEqual(p['original_hlt']['battery_w'], 18)

    def test_hint_is_not_residency(self):
        s = example().replace('c6=61250000000', 'c6=0')
        self.assertEqual(analyze(s)['phases']['scaled_c6']['residency_pct']['c6'], 0)

    def test_partial_or_invalid(self):
        for before, after in [('fault=0','fault=3'), ('final=9472','final=3072'),
                              ('ctl=3072','ctl=9472'), ('max3=9999','max3=21000'),
                              ('c6=3499','c6=0'), ('i=3','i=4'), ('mperf=8750000000 ', 'mperf=0 '),
                              ('c6=61250000000','c6=99999999999'), ('intervals=1','intervals=2'),
                              ('input_us=219999900','input_us=200000000')]:
            s = example().replace(before, after)
            with self.subTest(before=before), self.assertRaises(ValueError):
                analyze(s)

    def test_missing_battery_sample(self):
        s = '\n'.join(line for line in example().splitlines() if not line.startswith('pro112-drain: us=11'))
        with self.assertRaises(ValueError):
            analyze(s)

    def test_peers(self):
        from pro112_cpu import peer_report
        header = 'pro112-peers: native=1 launched=254 ready=254 started=254 sampled=254 stopped=254 max_us=81'
        rows = [f'pro112-peer: id={i} waits=4 tsc=400000000000 c6=300000000000 fault=0' for i in range(1, 8)]
        text = '\n'.join([example(), header, *rows])
        self.assertEqual(analyze(text, True)['peers']['core_c6_pct_by_apic_id']['7'], 75)
        with self.assertRaises(ValueError):
            analyze(example(), True)
        for bad in (text.replace('id=7', 'id=6'), text.replace('fault=0', 'fault=1'),
                    text.replace('stopped=254', 'stopped=252'), text.replace('max_us=81', 'max_us=20001'),
                    text.replace('c6=300000000000', 'c6=500000000000')):
            with self.assertRaises(ValueError):
                peer_report(bad)
        vm = text.replace('native=1', 'native=0').replace('waits=4 tsc=400000000000 c6=300000000000',
                                                           'waits=0 tsc=0 c6=0')
        self.assertEqual(peer_report(vm, False)['max_ack_us'], 81)
        with self.assertRaises(ValueError):
            peer_report(vm)

    def test_all_thread_request(self):
        from pro112_cpu import ratio_report
        lines = []
        for i in range(1, 8):
            old = 0x100002500 | i
            low = 0x100000c00 | i
            lines.append(f'pro112-ratio: id={i} original={old} low={low} restored={old} '
                         f'final={old} owned=0 misc=327680')
        s = '\n'.join(lines)
        self.assertEqual(ratio_report(s), {str(i): 37 for i in range(1, 8)})
        for bad in (s.replace('id=1 ', 'id=2 '), '\n'.join(lines[:-1]), s.replace('owned=0', 'owned=1'),
                    s.replace('low=', 'low=1'), s.replace('restored=', 'restored=1'),
                    s.replace('final=', 'final=1'), s.replace('misc=327680', 'misc=0')):
            with self.assertRaises(ValueError):
                ratio_report(bad)

    def home_example(self, deep=False, early=False):
        s = idle_example().split('pro112-drain:')[0].replace('dims=1', 'dims=2')
        s = s.replace('191000000 input_us=190000000', '115000000 input_us=114990000')
        s = s.replace('first_us=115000000 last_us=175000000 gaps=100 off_us=57000000',
                      'intervals=2 first_us=70500000 last_us=224900000 gaps=300 off_us=88000000')
        lines = [s.replace('writes=202', 'writes=602'),
                 'pro112-idle: dim=1 at_us=180000000 input_us=120000000',
                 'pro112-idle: dim=0 at_us=225000000 input_us=120000000',
                 'pro112-cpu-home: fault=0 cycles=2 restores=2 original=9472 target=3072 final=9472 waits=8700 max_us=9890',
                 'pro112-peers: native=1 launched=254 ready=254 started=254 sampled=254 stopped=254 max_us=40']
        peer = 'c6=300000000000 c7=290000000000' if deep else 'c6=590000000000'
        for i in range(1, 8):
            lines.append(f'pro112-peer: id={i} waits=6 tsc=600000000000 {peer} fault=0')
            lines.append(f'pro112-ratio: id={i} original=9472 low=3072 restored=9472 final=9472 owned=0 misc=327680')
        if early:
            lines[0] = lines[0].replace('first_us=70500000', 'first_us=25010000').replace('off_us=88000000',
                'off_us=179000000 rc6_ticks=130000000 rc6_invalid=0')
            lines.extend(['pro112-early: active=1 at_us=25000000 input_us=10000000',
                          'pro112-early: active=0 at_us=114999900 input_us=114990000',
                          'pro112-early: active=1 at_us=135000000 input_us=120000000',
                          'pro112-early: active=0 at_us=224999900 input_us=120000000'])
        for t in range(20 if early else 50, 226, 2):
            lines.append(f'pro112-drain: us={t*10**6} ua=-1500000 uv=12000000 cpu_us={t*10**6} '
                         f'flags=3 energy={t*8*2**14} shift=14 mperf={t*250000000} nominal=2500')
        aperf = idle = 0
        times = [25, 115, 135, 225] if early else [70, 115, 180, 225]
        for i, t in enumerate(times):
            counts = f'c3=0 c6=0 c7={idle} pc2=0 pc3=0 pc7=0' if deep else f'c6={idle}'
            lines.append(f'pro112-cpu-point: i={i} us={t*10**6} tsc={t*2500000000} aperf={aperf} '
                         f'mperf={t*250000000} energy={t*6*2**14} {counts} pc6=0 ctl=3072')
            if i < 3:
                dt = times[i+1]-t
                aperf += dt*(3600 if i == 1 else 1200)*100000
                if i != 1:
                    idle += dt*2250000000
        return '\n'.join(lines)

    def test_early_idle(self):
        text = self.home_example(deep=True, early=True)
        report = analyze(text)
        self.assertEqual(report['windows']['ac']['bright']['package_w'], 8)
        self.assertEqual(report['windows']['input']['dimmed']['battery_w'], 18)
        self.assertEqual(report['phases']['active_again']['active_mhz'], 3600)
        self.assertIsNone(report['phases']['active_again']['battery_w'])
        self.assertEqual(report['phases']['idle_to_ac']['residency_pct']['c7'], 90)
        for bad in ('active=1', 'at_us=25000000', 'input_us=120000000', 'off_us=179000000'):
            with self.assertRaises(ValueError):
                analyze(text.replace(bad, bad.split('=')[0]+'=0', 1))

    def test_deep_idle(self):
        text = self.home_example(deep=True)
        text = text.replace('off_us=88000000', 'off_us=88000000 rc6_ticks=55000000 rc6_invalid=0')
        report = analyze(text)
        self.assertEqual(report['phases']['dim_to_ac']['residency_pct']['c7'], 90)
        self.assertEqual(report['phases']['dim_to_ac']['residency_pct']['pc7'], 0)
        self.assertEqual(report['peers']['core_c7_pct_by_apic_id']['6'], 48.33)
        self.assertEqual(report['graphics']['rc6_pct_of_gaps'], 80)
        for bad in (text.replace('rc6_invalid=0', 'rc6_invalid=1'),
                    text.replace('rc6_ticks=55000000', 'rc6_ticks=75000000')):
            self.assertIsNone(analyze(bad)['graphics']['rc6_pct_of_gaps'])
        for bad in (text.replace('pc2=0 ', '', 1), text.replace('pc7=0', 'pc7=1000000000000', 1),
                    text.replace('c7=290000000000', 'c7=310000000000'), text.replace('rc6_ticks=55000000', '')):
            with self.assertRaises(ValueError):
                analyze(bad)

    def test_home_input_then_ac(self):
        text = self.home_example()
        result = analyze(text)
        self.assertEqual([p['active_mhz'] for p in result['phases'].values()], [1200, 3600, 1200])
        self.assertEqual(result['phases']['dim_to_ac']['residency_pct']['c6'], 90)
        for bad in ('restores=2', 'cycles=2', 'waits=8700', 'final=9472', 'low=3072', 'ctl=3072'):
            with self.assertRaises(ValueError):
                analyze(text.replace(bad, bad.split('=')[0]+'=0'))
