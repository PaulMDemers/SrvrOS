import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_dsl import trace


class CounterTrace(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'capture'
            subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra',
                            '-Werror', '-DSRVROS_PRO121_AUTO', '-Ikernel/include',
                            'tools/test_pro121_dsl.c', 'kernel/src/drivers/intel_display_capture.c',
                            '-o', binary], cwd=Path(__file__).resolve().parents[1], check=True)
            cls.log = subprocess.check_output([binary], text=True)

    def test_separate_transitions(self):
        result = trace(self.log, 2, 20005)
        self.assertEqual(result['wrap_lines'], [[1645, 0]])
        self.assertEqual(result['frame_change_lines'], [[1599, 1600]])
        self.assertEqual(result['discarded'], 1)
        self.assertTrue(result['nominal_consistent'])
        self.assertFalse(result['live_scheduling_allowed'])
        self.assertFalse(result['native_retirement_allowed'])
        self.assertFalse(result['native_vtd_allowed'])

    def test_interior_phase_error(self):
        log = self.log.replace('line=993 ', 'line=983 ', 1)
        result = trace(log, 2, 20005)
        self.assertFalse(result['nominal_consistent'])
        self.assertGreater(result['excess_phase_us'], 80)

    def test_bad_receipts(self):
        for old, new in [('i=1 ', 'i=0 '), ('width=1 ', 'width=51 '),
                         ('line=500 ', 'line=1646 '), ('overflow=0', 'overflow=1'),
                         ('frame=100', 'frame=99'), ('grant=0', 'grant=1'),
                         ('writes=0', 'writes=1'), ('ok=1999', 'ok=2000'),
                         ('wraps=1', 'wraps=2'), ('edges=1', 'edges=0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                trace(self.log.replace(old, new, 1), 2, 20005)
        for start, end in [(4, 20005), (2, 20002)]:
            with self.assertRaises(ValueError):
                trace(self.log, start, end)
