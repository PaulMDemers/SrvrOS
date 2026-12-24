"""Ordered held-pair evidence checks and two synthetic Pro wake states."""
import os
import subprocess
import unittest

from pro121_held_trial import VERSION, boot, evidence
from test_pro121_cache_trial import example

RELEASE = '0123456789abcdef'
CMD = boot.limine_config(RELEASE, VERSION).split('cmdline: ')[1].splitlines()[0]


def fixture():
    cache = example().splitlines()
    cache[19] = cache[19].replace('phase=6', 'phase=3')
    final = [cache[11].replace('point=1', 'point=2').replace('110', '310').replace('150', '350'),
             *cache[12:19]]
    return '\n'.join(['cmdline: '+CMD, *cache[:20],
                      'pro121-held: begin holds=6 loans=2 pages=8320 bound=0',
                      'pro121-gt: enter quiet=1', 'pro121-wake: phase=8 maps=16',
                      'pro121-retire: samples=2 reads=92', 'pro121-controls: batches=2 epoch=0',
                      'pro121-init: state=1', 'pro121-held: start=151 prewake=160 before=175 after=200 released=210',
                      'pro121-held: post=1 passes=2 maps=4136 retained=0 drift=0 hits=0',
                      *final, 'pro121-pair: ram_model=1 first=65536', cache[20],
                      'pro121-held: result=1 points=5 returned=6 ring=1 sealed=1 bound=0 retire=0 grants=0'])


class Held(unittest.TestCase):
    def test_wake(self):
        for state in (16, 17):
            for cut in range(4):
                with self.subTest(state=state, cut=cut):
                    subprocess.run([str(boot.ROOT/'build/tests/pro121-held-adapter'), str(100*cut+state)],
                                   input=CMD+'\n', text=True, check=True, env=dict(os.environ, PRO121_REPORT='1'),
                                   stdout=subprocess.PIPE, timeout=30)

    def test_observation(self):
        report = evidence(fixture(), RELEASE)
        self.assertEqual(report['reader_interval_us'], 25)
        self.assertEqual(report['cache']['elapsed_us'], [40]*3)
        self.assertFalse(report['gpu_visibility_verified'] or report['flip_allowed'])
        self.assertNotIn('srvros.pro121-cache=', CMD)
        self.assertIn('srvros.pro121-wake=cooperative-efi srvros.pro121-held=readers srvros.pro121-cycle=auto', CMD)

    def test_bad_observations(self):
        text = fixture()
        for old, new in [('points=5', 'points=4'), ('returned=6', 'returned=5'), ('loans=2', 'loans=1'),
                         ('phase=3 ok=1', 'phase=6 ok=1'), ('sealed=1', 'sealed=0'),
                         ('drift=0', 'drift=1'), ('start=151', 'start=149'), ('released=210', 'released=311'),
                         ('after=200', 'after=174'), ('held=readers', 'held=other'), ('begin=310', 'begin=209')]:
            self.assertIn(old, text)
            with self.subTest(old=old), self.assertRaises(ValueError):
                evidence(text.replace(old, new), RELEASE)
        for line in text.splitlines():
            with self.subTest(line=line), self.assertRaises(ValueError):
                evidence(text.replace(line, '', 1), RELEASE)
            with self.subTest(duplicate=line), self.assertRaises(ValueError):
                evidence(text+'\n'+line, RELEASE)
        with self.assertRaises(ValueError):
            evidence(text.replace('pro121-gt: enter quiet=1', '')+'\npro121-gt: enter quiet=1', RELEASE)


if __name__ == '__main__':
    unittest.main()
