"""Exercise the paired ordinary-write scheduler and its independent receipt parser."""
from pathlib import Path
import subprocess
import tempfile
import unittest
from pro121_launch import DESKTOP,check,expected


class Launch(unittest.TestCase):
    def test_real_retry(self):
        root=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            binary=Path(tmp)/'launch'
            subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-I',root/'kernel/include',
                            Path(__file__).with_suffix('.c'),'-o',binary],check=True)
            self.assertIn('PASS 8230',subprocess.check_output([binary],input='',text=True))

    def test_screen_edges(self):
        for y,h in ((0,8),(14,750),(320,768),(800,800),(1599,1)):
            for line in range(1646):
                mode,delay=expected(y,1152,h,[1,2,line,0,0],0,1,False)
                should_wait=(line-y)%1646<h+8 or (y-line)%1646<164
                self.assertEqual(mode,int(should_wait))
                self.assertEqual(bool(delay),should_wait)
                self.assertLessEqual(delay,10000)

    def test_limit_and_refusal(self):
        self.assertEqual(expected(320,1152,768,[0,2,572,1,1],8,10000,False),(2,0))
        self.assertEqual(expected(320,1152,768,[0,2,1200,1,2],0,2,False),(1,20))
        self.assertEqual(expected(320,1152,768,[0,6,1200,1,1],0,6,False),(1,20))
        self.assertEqual(expected(320,1152,801,[0,1,1200,1,1],0,1,False),(3,0))

    def test_trace(self):
        delay=expected(320,100,10,[10,11,320,0,0],0,1,False)[1]
        log=f'''{DESKTOP}
pro121-launch-end: 2 0
pro121-launch: 0 0 256 320 100 10 0 1 {delay} 10 11 320 0 0
pro121-launch: 1 0 256 320 100 10 1 0 0 210 211 340 0 0'''
        data=[[0,3,3,256,320,100,10,214,215,340,0,0,242,244,343,0,0]]
        def score(text,order=250):
            frames=[dict(first_chunk=0,chunks=1,begin_us=5,ordered_us=order)]
            return check(text,data,frames,False)
        result=score(log)
        self.assertEqual(result['automatic']['delayed'],1)
        self.assertEqual(result['admitted'],1)
        self.assertEqual(score(log,1800)['exceptions'][0]['status'],'overrun')
        for bad in (log.replace('2 0\n','2 1\n'),log.replace('256 320','257 320',1),
                    log.replace('1 0 256','1 1 256'),log.replace('211 340','211 320'),
                    log.replace(' 1 0 0 210',' 1 2 0 210'),log.replace(' 210 211',' 310 311')):
            self.assertNotEqual(bad,log)
            with self.assertRaises(ValueError):score(bad)
