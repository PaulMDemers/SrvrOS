import subprocess
import tempfile
import unittest
from pathlib import Path

from pro121_usb_gap import replay


class USBGapTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'probe'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', Path(__file__).with_suffix('.c'),
                            '-o', binary], check=True)
            cls.text = subprocess.check_output([binary], text=True) + """pro121-ref: 0 1 2 3
pro121-ref: 2 40000 40001 40002
pro121-bulk: 0 9990 30560 2 33 6 1 512 1 9980
pro121-yield: 0 456 0 11020 70 1 0 1
pro121-edge: 1 1 11030 10500 0 0 0 0 0 0 0 0 0 0 0 0
workspace-cost: version=3 name=session-a.log start_us=9000 end_us=32000 bytes=1
"""
        cls.cost = dict(report=dict(tick=dict(tsc=dict(mhz=1),count=4)),
                        yields=[dict(caller='storage_bulk_transfer')])

    def test_join(self):
        r = replay(self.text,self.cost)
        self.assertEqual((r['transfers'],r['yields'],r['waits']), (1,1,1))
        self.assertEqual(r['spans'][0]['logger'],'session-a.log')
        self.assertEqual(r['spans'][1]['spins'],512)
        self.assertTrue(r['longest'][0]['poll_covers_nominal'])
        self.assertEqual(r['longest'][0]['poll_to_tick_us'],20)

    def test_invalid(self):
        for old,new in [('1 1 2 0 50','1 1 2 1 50'),('11020 70','11020 90'),
                        ('30560 2 33 6','30560 2 33 5'),('11010 256','11010 255'),
                        ('768 11100','768 11101'),('1 1 11030','1 2 11030')]:
            self.assertIn(old,self.text)
            with self.subTest(old=old),self.assertRaises(ValueError):
                replay(self.text.replace(old,new),self.cost)
