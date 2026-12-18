import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_band_trace import match, measure
from test_pro121_copy import fixture


class BandTraceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'trial'
            subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra',
                            '-Werror', '-Ishared/include', 'tools/test_pro121_band_trace.c',
                            '-o', binary], check=True, cwd=Path(__file__).resolve().parents[1])
            output = subprocess.check_output([binary], text=True)
        cycle = fixture().splitlines()
        cls.text = '\n'.join([cycle[0], output, *cycle[-5:]])

    def test_actual_probe(self):
        r = measure(self.text)
        self.assertEqual(len(r['samples']), 66)
        self.assertEqual(r['cases']['full']['intervals'], 30)
        self.assertEqual(r['cases']['window_move']['intervals'], 16)
        self.assertEqual(r['cases']['control']['intervals'], 14)
        self.assertEqual(r['cases']['window_move']['copy']['max'], 401)
        self.assertFalse(r['visibility_measured'] or r['live_scheduling_allowed'])
        pairs = match(self.text, r['samples'])
        self.assertEqual(pairs['matched'], 66)
        self.assertEqual(pairs['unqualified'], [])

    def test_fail_closed(self):
        for old, new in [('band: 0 0', 'band: 0 1'), ('band: 1 ', 'band: 0 '),
                         ('band: 2 ', 'lost: 2 '), ('dropped=0', 'dropped=1'),
                         ('256 320 1024', '256 321 1024'), ('schedule=0', 'schedule=1'),
                         ('status=0', 'status=1')]:
            self.assertIn(old, self.text)
            text = self.text.replace(old, new, 1)
            with self.subTest(old=old), self.assertRaises(ValueError):
                match(text, measure(text)['samples'])
