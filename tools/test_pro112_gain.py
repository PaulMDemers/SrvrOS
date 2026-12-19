import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro112_gain import replay
from pro112_ring import compare

TRACE = """pro112-gain: v=1 service=continuous speed=3 acceleration=0
pro112-ring: v=1 mode=0 probes=0 served=0
pro112-ring: v=1 mode=1 probes=12 served=2
pro112-pointer: v=1 rows=5 full=0
p112 1 1000 0 0 0 1
p112 1 3000 2998 687194767360 42949672960 2162689
p112 1 5000 4998 1374389534720 42949672960 2162689
p112 3 6000 1100 1200 6 1
p112 2 6010 3001 5001 85899345920 0
pro112-pointer: end
"""


class GainTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name)/'replay'
        subprocess.run([os.environ.get('HOST_CC', 'cc'), '-std=c11', '-Ikernel/include',
                        '-Ishared/include', 'tools/pro112_gain.c', 'kernel/src/drivers/trackpad_pointer.c',
                        '-o', cls.binary], cwd=Path(__file__).resolve().parents[1], check=True)

    def test_batched(self):
        result = replay(TRACE, self.binary)
        for key in ('linear', 'linear_2ms', 'linear_16667us'):
            self.assertEqual(result['policies'][key]['maximum'], 20)
        self.assertEqual(result['policies']['accelerated']['maximum'], 60)
        self.assertEqual(result['report_mismatches'], 0)
        self.assertEqual(compare(TRACE)['inline_reports'], 2)

    def test_scroll_rebases_pointer(self):
        text = TRACE.replace('rows=5', 'rows=7').replace(
            'p112 1 5000', 'p112 1 3500 0 0 0 2\np112 1 4000 0 687194767360 0 1\np112 1 5000')
        result = replay(text, self.binary)
        self.assertEqual(result['scroll_resets'], 1)
        self.assertEqual(result['policies']['linear']['maximum'], 20)
        for flags in (258, 131074):
            with self.assertRaises(ValueError):
                replay(text.replace('3500 0 0 0 2', f'3500 0 0 0 {flags}'), self.binary)

    def test_refusals(self):
        for before, after in [('2162689', '2149646337'), ('2162689', '2116091905'),
                              (' 0 0 1\n', ' 0 0 3\n'), ('687194767360', '0')]:
            with self.assertRaises(ValueError):
                replay(TRACE.replace(before, after), self.binary)
        with self.assertRaises(ValueError):
            compare(TRACE.replace('1200 6 1', '1200 6 0'))
