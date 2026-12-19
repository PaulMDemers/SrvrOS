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

    def test_if(self):
        r = replay(self.text,self.cost)
        self.assertEqual(r['if_enabled'], dict(start=0,finish=0,irq0_samples=1,irq0_set=1))
        self.assertEqual(r['spans'][0]['if_bits'],dict(poll=0,leave=0,resume=1,finish=0,irq0_saved=[1]))
        self.assertEqual(r['spans'][1]['if_bits'],dict(poll=1,leave=1,resume=0,finish=0,irq0_saved=[]))
        self.assertEqual(r['longest'][0]['irq0_saved_if'],1)
        clear = replay(self.text.replace('usb-irq: 0 1 2','usb-irq: 0 1 1'),self.cost)
        self.assertEqual(clear['longest'][0]['irq0_saved_if'],0)

    def test_if_invalid(self):
        for old,new in [('usb-if: 0','usb-if: 1'),('usb-if: 1 1','usb-if: 1 0'),
                        ('usb-if: 0 0','usb-if: 0 2'),('usb-irq: 0 1 2','usb-irq: 0 1 0'),
                        ('usb-irq: 0 1 2','usb-irq: 0 2 2'),('usb-flags: 0','usb-flags: 1'),
                        ('usb-if:', 'missing:'),('usb-irq:', 'missing:'),('usb-gap: 3','usb-gap: 1')]:
            self.assertIn(old,self.text)
            with self.subTest(old=old),self.assertRaises(ValueError):
                replay(self.text.replace(old,new),self.cost)

    def test_legacy(self):
        legacy = '\n'.join(line for line in self.text.splitlines()
                           if not line.startswith(('pro121-usb-chain:', 'pro121-usb-if:', 'pro121-usb-irq:', 'pro121-usb-flags:')))
        r = replay(legacy.replace('usb-gap: 3','usb-gap: 1'),self.cost)
        self.assertNotIn('if_enabled',r)
        self.assertNotIn('irq0_saved_if',r['longest'][0])

    def test_short_chain(self):
        text = self.text.replace('usb-gap: 3 1 1 2 0 50','usb-gap: 3 3 3 2 0 300')
        text = text.replace('usb-flags: 0 0','usb-flags: 1 0')
        text = text.replace('usb-chain: 1 1 512 10000 20550 0 1 1 1 1',
                            '''usb-chain: 1 0 31 9000 200 0 0 0 0 0
pro121-usb-chain: 2 1 13 100 300 1 1 0 1 0
pro121-usb-chain: 3 1 512 400 20550 0 0 1 0 1''')
        text = text.replace('bulk: 0 9990', '''bulk: 0 8990 9210 2 33 6 0 31 1 8980
pro121-bulk: 1 9290 9610 2 33 6 1 13 1 9280
pro121-bulk: 2 9990''')
        for i in (0,1):
            text = text.replace(f'usb-span: {i} 1 ',f'usb-span: {i} 3 ')
        for interval, phase in [(11530,'transfer'), (11830,'gap_before')]:
            r = replay(text.replace('11030 10500', f'11030 {interval}'), self.cost)
            self.assertEqual(r['chain'][1]['gap_before'],
                             dict(us=100,epochs=1,ticks=1,from_if=0,to_if=1))
            self.assertEqual(r['longest'][0]['preceding_unserviced'],2)
            self.assertEqual(r['longest'][0]['nominal_location']['phase'],phase)
        for a,b in [('13 100 300','13 0 300'), ('13 100 300','13 100 301'),
                    ('usb-chain: 2','usb-chain: 1'), ('usb-chain: 2','lost: 2'),
                    ('300 1 1 0 1 0','300 1 0 0 1 0'), ('300 1 1 0','300 0 1 0')]:
            self.assertIn(a,text)
            with self.subTest(a=a),self.assertRaises(ValueError):
                replay(text.replace(a,b),self.cost)
