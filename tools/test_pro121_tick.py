from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_tick import audit, decode
from test_pro121_timer import example


class TickTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'tick'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', Path(__file__).with_suffix('.c'),
                            '-o', binary], check=True)
            lines = subprocess.check_output([binary], text=True).splitlines()
        # Replace host TSC brackets with a deterministic 2.7 GHz reference.
        for i, pm in enumerate((1, 7500021, 16001001)):
            lines[i+1] = f'pro121-ref: {i} {pm*2700-27} {pm} {pm*2700+27}'
        cls.trace = '\n'.join(lines)

    def test_report(self):
        worker, _ = example()
        marker = 'pro121-cycle: desktop_returned='
        text = ('clock: reference=acpi-pm port=608\n'
                'lapic: timer vector=32 initial_count=500 calibrated=yes target=100Hz\n'
                + worker.replace(marker, self.trace+'\n'+marker))
        result = audit(text)
        self.assertEqual(result['tsc']['mhz'], 2700)
        self.assertEqual(result['segment_difference_ppm'], 0)
        self.assertEqual(result['service_us']['max'], 20)
        self.assertAlmostEqual(result['service_us']['mean'], 10+10/1600)
        self.assertEqual(result['jitter_vs_100hz_us'], [-1, 1])
        self.assertEqual(result['active']['peak_us'], 20)
        self.assertFalse(result['live_scheduling_allowed'])
        with self.assertRaises(ValueError):
            audit(text.replace('acpi-pm', 'pit'))

    def test_reject(self):
        lines = self.trace.splitlines()
        for bad in (lines[:-1], lines+[lines[-1]], lines[:4]+lines[5:],
                    [lines[0].replace('overflow=0', 'overflow=1')]+lines[1:],
                    lines[:2]+['pro121-ref: 1 100 1 200']+lines[3:],
                    lines[:-1]+[lines[-1].rsplit(' ', 1)[0]+' 1']):
            with self.assertRaises(ValueError):
                decode('\n'.join(bad))
