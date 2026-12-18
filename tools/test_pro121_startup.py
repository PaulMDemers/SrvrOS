from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_startup import analyze


class StartupTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'startup'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', Path(__file__).with_suffix('.c'),
                            '-o', binary], check=True)
            cls.busy = subprocess.check_output([binary, 'busy'], text=True)
            cls.trace = subprocess.check_output([binary], text=True)

    def test_nested_and_reacquired(self):
        result = analyze(self.trace, {'mhz': 100})
        self.assertEqual(result['initial_owner'], 'initial_owner')
        self.assertEqual(result['entry_to_release_us'], 4)
        self.assertEqual(result['return_to_release_us'], 3)
        self.assertEqual(result['release_to_desktop_selection_us'], 3)
        self.assertEqual(result['reacquisitions_before_selection'], 1)

    def test_busy(self):
        result = analyze(self.busy, {'mhz': 100})
        self.assertEqual(result['reacquisitions_before_selection'], 104)
        self.assertEqual(result['edges'][-1]['owner'], 'other')
        with self.assertRaises(ValueError):
            analyze(self.busy.replace('101 100', '100 100'), {'mhz': 100})

    def test_invalid(self):
        for bad in ('2 12 0 4', '4 500 4 2', '7 800 5 1', '11 1200 4 3'):
            self.assertIn(bad, self.trace)
            with self.assertRaises(ValueError):
                analyze(self.trace.replace(bad, bad[:-1]+'9'), {'mhz': 100})
