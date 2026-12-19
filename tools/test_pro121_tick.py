from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_tick_edges import correlate
from pro121_windows import observe
import pro121_callers as callers
from pro121_yields import analyze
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

    def workload(self):
        worker, _ = example()
        marker = 'pro121-cycle: desktop_returned='
        text = ('clock: reference=acpi-pm port=608\n'
                'lapic: timer vector=32 initial_count=500 calibrated=yes target=100Hz\n'
                + worker.replace(marker, self.trace+'\n'+marker))
        return text

    def test_jitter(self):
        text = self.workload()
        result = correlate(text)
        self.assertEqual(result['shortest'][0]['index'], 101)
        peak = result['longest'][0]
        self.assertEqual(peak['index'], 100)
        self.assertEqual(peak['last_complete'], 'SYS_GFX_BLIT_RECT')
        self.assertEqual(peak['longest_site'], 'blit')
        self.assertEqual(peak['spans'], 2)
        self.assertTrue(peak['covers_nominal'])
        self.assertEqual(peak['offset_us'], 1)
        self.assertEqual(peak['next_gap_us'], 9999)
        self.assertFalse(result['causal_attribution'])
        edge = next(s for s in text.splitlines() if s.startswith('pro121-edge: 1 100 '))
        for bad in ('', edge+'\n'+edge, edge.replace(' 100 ', ' 99 '),
                    edge.rsplit(' ', 1)[0]+' 90000', edge.replace(' 2 6 ', ' 2 3 ')):
            with self.assertRaises(ValueError):
                correlate(text.replace(edge, bad))

    def test_windows(self):
        text = self.workload()
        report = observe(text)
        late = report['longest'][0]['window']
        self.assertEqual(late['graphics'], 'surface_copy')
        self.assertTrue(late['covers_nominal'])
        self.assertEqual(late['switches'], 0)
        self.assertIn('io_yield', late['last_before_tick_us'])
        early = report['shortest'][0]['window']
        self.assertTrue(early['first_dispatch_after_halt'])
        self.assertEqual(early['switches'], 2)
        row = next(s for s in text.splitlines() if s.startswith('pro121-window: 101 '))
        for bad in ('', row+'\n'+row, row.replace(' 101 ', ' 102 '),
                    row.rsplit(' ', 2)[0]+' 0 0', row.rsplit(' ', 1)[0]+' 1'):
            with self.assertRaises(ValueError):
                observe(text.replace(row, bad))

    def test_callers(self):
        text = self.workload()
        sites = {123: dict(function='test', route='scheduler_io_yield')}
        report = callers.decode(text, sites)
        self.assertEqual(report['longest'][0]['io_yield'], sites[123])
        self.assertEqual(len(report['simulation']), 7)
        self.assertTrue(callers.scenarios(report))
        for bad in (text.replace('pro121-site: 123', 'pro121-site: 456'),
                    text.replace('pro121-budget: v=1 valid=1', 'pro121-budget: v=1 valid=0'),
                    text.replace('pro121-caller: 100 123', 'pro121-caller: 100 0'),
                    text.replace('pro121-sim: 250 ', 'pro121-sim: 125 ')):
            with self.assertRaises(ValueError):
                callers.decode(bad, sites)

    def test_tail_branch(self):
        lines = ['100 <scheduler_io_yield>:', '110 <command>:',
                 '110: e8 00 00 00 00 call 150 <timed_checkpoint>',
                 '120: e8 00 00 00 00 call 100 <scheduler_io_yield>',
                 '150 <timed_checkpoint>:',
                 '157: 0f 84 00 00 00 00 je 180 <scheduler_io_checkpoint>',
                 '161: e8 00 00 00 00 call 180 <scheduler_io_checkpoint>']
        sites = callers.map_sites(lines)
        self.assertEqual(sites[callers.fingerprint(0x115, 0x100)]['function'],
                         'command via timed_checkpoint')
        for bad in (lines+[lines[-1]], lines[:2]+lines[3:],
                    lines+['170 <other>:', lines[5]]):
            with self.assertRaises(ValueError):
                callers.map_sites(bad)

    def test_yield_cost(self):
        text = self.workload()
        sites = {123: dict(function='test', route='scheduler_io_checkpoint')}
        result = analyze(text, sites)
        self.assertAlmostEqual(result['classes']['graphics']['median_us'], 400/2700)
        self.assertEqual(result['classes']['uninterrupted']['count'], 1)
        self.assertEqual(result['additional'], 0)
        self.assertEqual(result['graphics']['surface_copy']['existing'], 1)
        row = next(s for s in text.splitlines() if s.startswith('pro121-yield: '))
        for suffix, key in [(' 1 0 1', 'dispatched'), (' 0 2 0', 'switched')]:
            sample = analyze(text.replace(row, row.rsplit(' ',3)[0]+suffix), sites)
            self.assertEqual(sample['classes'][key]['count'], 1)
        for bad in ('', row+'\n'+row, row.replace(' 123 ', ' 124 '),
                    row.rsplit(' ',3)[0]+' 0 0 1', row.replace(' 400 ', ' 0 ')):
            with self.assertRaises(ValueError):
                analyze(text.replace(row,bad), sites)
        with self.assertRaises(ValueError):
            analyze(text.replace('pro121-g250: 4 ', 'pro121-g250: 3 '), sites)

    def test_report(self):
        text = self.workload()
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
        lines = [s for s in self.trace.splitlines() if s.startswith(('pro121-tick:', 'pro121-ref:', 'pro121-irq:'))]
        for bad in (lines[:-1], lines+[lines[-1]], lines[:4]+lines[5:],
                    [lines[0].replace('overflow=0', 'overflow=1')]+lines[1:],
                    lines[:2]+['pro121-ref: 1 100 1 200']+lines[3:],
                    lines[:-1]+[lines[-1].rsplit(' ', 1)[0]+' 1']):
            with self.assertRaises(ValueError):
                decode('\n'.join(bad))
