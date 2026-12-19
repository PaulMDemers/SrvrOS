from pathlib import Path
import subprocess
import tempfile
import unittest
from pro121_order import analyze


class OrderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'order'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', Path(__file__).with_suffix('.c'),
                            '-o', binary], check=True)
            cls.text = 'pro121-ready: 65\n'+subprocess.check_output([binary], text=True)

    def read(self, text):
        return analyze(text, dict(edges=[dict(tsc=800,event='entry'),dict(tsc=1000,event='return')]),
                       [(0,1,0,2),(2,1500,150,1501)], dict(mhz=10,high_mhz=10,low_mhz=10))

    def test_order(self):
        report = self.read(self.text)
        self.assertNotIn('private', self.text)
        self.assertFalse(report['literal_request']['success'])
        self.assertEqual(report['first_workspace']['entry_us'], -60)
        self.assertEqual(report['first_workspace']['resolved_us'], -20)
        self.assertEqual(report['covering_copy'], [1])
        self.assertTrue(all(t['first_workspace'] and t['desktop']=='ready' for t in report['transfers']))

    def test_invalid(self):
        for old,new in [('65','90'), ('200 300 1200','200 300 0'), ('400 500','400 0'), ('12 200','12 210'),
                        ('1 700','0 700'), ('1 512 1','1 512 0')]:
            self.assertIn(old,self.text)
            with self.assertRaises(ValueError):
                self.read(self.text.replace(old,new))
