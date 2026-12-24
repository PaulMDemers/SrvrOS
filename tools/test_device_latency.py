import json
import os
import sys
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

from device_latency import analyze

ROOT = Path(__file__).resolve().parents[1]


class DeviceLatency(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'latency'
            subprocess.run([*shlex.split(os.environ.get('HOST_CC', 'cc')), '-std=c11',
                            '-Wall', '-Wextra', '-Werror', '-I', 'kernel/include',
                            'tools/test_device_latency.c', '-o', binary], cwd=ROOT, check=True)
            cls.log = subprocess.check_output([binary], text=True)

    def test_capture_replay(self):
        # The report queued during flip 8 belongs to frame 9.
        result = analyze('boot\n' + self.log + 'handback\n')
        self.assertEqual((result['observed'], result['reports'], result['frames']), (2, 3, 2))
        metrics = result['metrics']
        for name, expected in [('seen_to_dispatch', 3), ('dispatch_to_enqueue', 3),
                               ('oldest_to_scan', 10), ('latest_to_scan', 10),
                               ('entry_to_arm', 6), ('arm_to_accept', 10), ('frame_gap', 10),
                               ('scan_to_entry', 4), ('held_to_accept', 25), ('unheld_to_accept', 18),
                               ('first_seen_in_update', 30), ('last_seen_in_update', 29)]:
            self.assertEqual(metrics[name+'_us']['maximum'], expected, name)
        self.assertEqual(metrics['seen_to_accept_us'],
                         dict(count=2, median=29, p95=30, maximum=30))
        self.assertEqual(metrics['last_seen_in_update_us']['count'], 1)
        self.assertEqual(metrics['held_last_seen_in_update_us']['count'], 1)
        self.assertNotIn('unheld_last_seen_in_update_us', metrics)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / 'exit.log'
            command = [sys.executable, ROOT / 'tools/device_latency.py', log]
            log.write_text(self.log)
            self.assertEqual(json.loads(subprocess.check_output(command)), analyze(self.log))
            log.write_text(self.log.replace('overflow=0', 'overflow=1'))
            result = subprocess.run(command, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(result.stdout, b'')
            self.assertIn(b'clipped', result.stderr)

    def test_change_in_tail_latency(self):
        lines = ['device-latency: v=1 rows=60 overflow=0']
        for i in range(1, 21):
            start = i*100
            lines.extend([f'dl1 1 {start+2} {start} {start+1} 1 0',
                          f'dl1 2 {start+3} 1 0 1 2',
                          f'dl1 3 {start+i+5} {start+4} {start+5} {i} 0'])
        lines.append('device-latency: end')
        result = analyze('\n'.join(lines))
        self.assertEqual(result['metrics']['unheld_last_seen_in_update_us'],
                         dict(count=20, median=15, p95=24, maximum=25))

    def test_clipped_and_unobserved(self):
        result = analyze(self.log.replace(' 3\n', ' 1\n'))
        self.assertEqual(result['stationary_scans'], 1)
        self.assertNotIn('last_seen_in_update_us', result['metrics'])
        self.assertEqual(result['metrics']['seen_to_accept_us']['count'], 2)

    def test_distinct_scans_with_equal_timestamps(self):
        log = """device-latency: v=1 rows=5 overflow=0
dl1 1 5 1 2 1 0
dl1 1 5 0 3 2 0
dl1 2 6 1 0 1 3
dl1 2 6 1 0 2 2
dl1 3 10 7 8 1 0
device-latency: end"""
        result = analyze(log)
        self.assertEqual(result['moving_scans'], 2)
        self.assertEqual(result['metrics']['reports_per_scan']['maximum'], 1)
        self.assertEqual(result['metrics']['last_seen_in_update_us']['count'], 1)

    def test_incomplete(self):
        for text in ('', self.log*2, self.log.split('device-latency: end')[0],
                     self.log.split('dl1 3 50')[0].replace('rows=7', 'rows=6')+'device-latency: end',
                     'device-latency: v=1 rows=1 overflow=0\ndl1 3 10 3 4 0 0\ndevice-latency: end'):
            with self.assertRaises(ValueError):
                analyze(text)

    def test_corrupt(self):
        for old, new in [('overflow=0', 'overflow=1'), ('rows=7', 'rows=6'), ('v=1', 'v=2'),
                         ('15 10 12', '15 14 12'), ('15 10 12', '15 10 16'),
                         ('20 2 0', '20 3 0'), ('20 2 0', '20 1 0'),
                         ('40 24 30', '40 19 30'), ('40 24 30', '40 24 41'),
                         ('50 44 46 9', '50 44 46 10'), ('42 1 0', '39 1 0'),
                         ('dl1 3 50', 'dl1 4 50'), ('dl1 3 50', 'dl1 3 -1'),
                         ('dl1 3 50', 'dl1 3 18446744073709551616')]:
            with self.subTest(change=new), self.assertRaises(ValueError):
                analyze(self.log.replace(old, new, 1))


if __name__ == '__main__':
    unittest.main()
