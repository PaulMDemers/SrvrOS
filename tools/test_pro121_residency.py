import unittest

from pro121_residency import report, STATES


def checkpoint(i):
    t = i * 10000000
    energy = (2**32 - 1 + (i - 1) * 6 * 10 * 16384) % 2**32
    counters = ' '.join(f'{key}={i * n}' for key, n in zip(STATES, [10, 20, 50, 20, 20, 10, 0]))
    return (f'workspace-scheduler: monotonic_us={t} sampled_ticks={i*1000} idle_ticks={i*990}\n'
            f'workspace-devices: power_state=2 flags=3 energy_shift=14 energy={energy} '
            f'sample_us={t} monotonic_us={t} samples={i*10} rejected=0 nominal_mhz=2700 '
            f'aperf={i*8} mperf={i*9}\n'
            f'workspace-idle: sample_us={t} valid=127 rejected=0 tsc_begin={100*i} '
            f'tsc_end={100*i} {counters}\n')


class Residency(unittest.TestCase):
    def test_overlap_wrap_and_scopes(self):
        a, b = checkpoint(1), checkpoint(2)
        result, = report(b + a + b)
        self.assertEqual(result['package_W'], 6)
        self.assertEqual(result['cpu0_active_MHz'], 2400)
        self.assertEqual(result['scheduler_idle_pct'], 99)
        self.assertEqual(list(result['residency_pct'].values()), [10, 20, 50, 20, 20, 10, 0])

    def test_refusals(self):
        a, b = checkpoint(1), checkpoint(2)
        for old, new in [('valid=127', 'valid=0'), ('flags=3', 'flags=7'),
                         ('core_c3=20', 'core_c3=0'), ('pkg_c7=0', 'pkg_c7=60'),
                         ('tsc_begin=200', 'tsc_begin=90'), ('rejected=0', 'rejected=1'),
                         ('mperf=18', 'mperf=9'), ('energy=983039', 'energy=4000000000'),
                         ('samples=20', 'samples=15')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                report(a + b.replace(old, new))
        with self.assertRaises(ValueError):
            report(a + checkpoint(3))
        with self.assertRaises(ValueError):
            report(a + b + b.replace('core_c3=20', 'core_c3=21'))


if __name__ == '__main__':
    unittest.main()
