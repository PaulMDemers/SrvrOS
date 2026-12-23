"""Exercise the paired ordinary-write scheduler and its independent receipt parser."""
from pathlib import Path
import subprocess
import tempfile
import unittest
from pro121_launch import DESKTOP,DIAGONAL,LARGE,EXTREME,FOURTH,check,expected,copy_budget


class Launch(unittest.TestCase):
    def test_real_retry(self):
        root=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            binary=Path(tmp)/'launch'
            subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-I',root/'kernel/include',
                            Path(__file__).with_suffix('.c'),'-o',binary],check=True)
            self.assertIn('PASS 52672 phases, faults, replay=6 delayed=6',
                          subprocess.check_output([binary],input=REPLAY,text=True))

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

    def test_diagonal(self):
        for y,w,h,misses in [(0,1152,832,30),(320,1184,804,2),(768,1152,832,30),
                              (320,1212,782,0),(320,1200,800,0)]:
            limits=0
            for line in range(1646):
                action,delay=expected(y,w,h,[1,2,line,0,0],0,1,False,True)
                self.assertEqual(action!=0,(line-y)%1646<h+8 or (y-line)%1646<175)
                self.assertLessEqual(delay,9999)
                self.assertEqual(bool(delay),action==1)
                limits+=action==2
            self.assertEqual(limits,misses)

    def test_large(self):
        for w,h,budget in [(1200,800,1650),(1152,832,1650),(1201,800,1800),
                           (1000,833,1800),(1840,625,1800),(1841,625,0),
                           (1260,912,1800),(1261,912,0),(1000,913,0)]:
            self.assertEqual(copy_budget(w,h,True,True),budget)
        for y in (0,320,688):
            for line in range(1646):
                mode,delay=expected(y,1260,912,[0,1,line,0,0],0,1,False,True,True)
                self.assertEqual(mode!=0,(line-y)%1646<920 or (y-line)%1646<190)
                self.assertLessEqual(delay,9999)
                if delay:
                    for extra in (0,1):
                        self.assertEqual(expected(y,1260,912,[0,1,line,0,0],1,
                            10000-delay+extra,False,True,True)[0],1+extra)

    def test_extreme(self):
        for w,h,budget in [(1200,800,1650),(1260,912,1800),(1261,912,2400),
                           (1538,1040,2400),(1539,1040,0),(1400,1041,0),
                           (1600,1000,2400),(1601,1000,0)]:
            self.assertEqual(copy_budget(w,h,True,True,True),budget)
        for line in range(1646):
            action,delay=expected(320,1630,980,[0,1,line,0,0],0,1,False,True,True,True)
            self.assertEqual(action!=0,(line-320)%1646<988 or (320-line)%1646<249)
            if delay:
                for extra in (0,1):
                    self.assertEqual(expected(320,1630,980,[0,1,line,0,0],2,
                        10000-delay+extra,False,True,True,True)[0],1+extra)

    def test_shared_boundaries(self):
        # Confirm both the observed time and the hint matter, without
        # charging composition or copy time to later clips.
        def score(spent,elapsed=5,requested=0,line=320):
            return expected(320,96,96,[0,5,line,0,0],1,elapsed,False,True,True,True,
                            left=1,spent=spent,requested=requested)
        delay=score(0)[1]
        self.assertGreater(delay,0)
        self.assertEqual(score(9995-delay),(1,delay))
        self.assertEqual(score(9996-delay),(2,0))
        self.assertEqual(score(0,requested=10001-delay),(2,0))
        self.assertEqual(score(10677),(2,0))
        self.assertEqual(score(10677,line=1000),(0,0))

    def test_fourth(self):
        for w,h,budget in [(1600,1000,2400),(1601,1000,3000),(1850,1000,3000),
                           (1851,1000,0),(1750,1056,3000),(1750,1057,0)]:
            self.assertEqual(copy_budget(w,h,True,True,True,True),budget)
        for y,w,h,misses in [(320,1766,1030,361),(320,1676,1042,373),(544,1750,1056,387)]:
            limits=0
            for line in range(1646):
                def try_at(spent):
                    return expected(y,w,h,[0,1,line,0,0],0,1,False,True,True,True,
                                    fourth=True,left=1,spent=spent)
                mode,delay=try_at(0)
                self.assertEqual(mode!=0,(line-y)%1646<h+8 or (y-line)%1646<308)
                limits+=mode==2
                if delay:
                    self.assertEqual(try_at(9999-delay),(1,delay))
                    self.assertEqual(try_at(10000-delay),(2,0))
            self.assertEqual(limits,misses)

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
        marker=LARGE+'\npro121-launch-tiers: 832 960000 1650 912 1150000 1800'
        self.assertEqual(score(log.replace(DESKTOP,marker))['admitted'],1)
        for invalid in (LARGE,marker.replace('1800','1799',1),marker.replace('912 1150000','911 1150000')):
            with self.assertRaises(ValueError):score(log.replace(DESKTOP,invalid))
        third=EXTREME+'\npro121-launch-three: 832 960000 1650 912 1150000 1800 1040 1600000 2400'
        self.assertEqual(score(log.replace(DESKTOP,third))['admitted'],1)
        for bad in (EXTREME,third.replace(' 2400',' 2399'),third+'\n'+marker.splitlines()[1]):
            with self.assertRaises(ValueError):score(log.replace(DESKTOP,bad))
        fourth=FOURTH+'\npro121-launch-four: 832 960000 1650 912 1150000 1800 1040 1600000 2400 1056 1850000 3000'
        shared=log.replace(DESKTOP,fourth+'\npro121-shared-wait: 10000 1 0').replace(' 0 0\npro121-launch: 1',' 0 0 1\npro121-launch: 1')+' 1'
        self.assertEqual(score(shared)['admitted'],1)
        for bad in (shared.replace(' 3000',' 2999'),shared.replace(' 1056',' 1057'),
                    shared.replace('fourth_pixels=1850000','fourth_pixels=1850001'),
                    shared.replace('launch-four:', 'launch-three:')):
            with self.assertRaises(ValueError):score(bad)
        result=score(log)
        self.assertEqual(result['automatic']['delayed'],1)
        self.assertEqual(result['admitted'],1)
        self.assertEqual(score(log,1800)['exceptions'][0]['status'],'overrun')
        updated=log.replace(DESKTOP,DIAGONAL)
        self.assertEqual(score(updated,1859)['admitted'],1)
        self.assertEqual(score(updated,1860)['exceptions'][0]['status'],'overrun')
        with self.assertRaises(ValueError):score(updated.replace('832','833'))
        for bad in (log.replace('2 0\n','2 1\n'),log.replace('256 320','257 320',1),
                    log.replace('1 0 256','1 1 256'),log.replace('211 340','211 320'),
                    log.replace(' 1 0 0 210',' 1 2 0 210'),log.replace(' 210 211',' 310 311')):
            self.assertNotEqual(bad,log)
            with self.assertRaises(ValueError):score(bad)


# y, width, height, observed first line and offline wait (µs) for
# the five size fallbacks of the original physical launch trial.
REPLAY="""274 1212 782 772 2975
286 1184 804 785 3188
350 1090 804 455 7187
418 1024 832 1087 1746
502 1102 814 755 5786
344 1316 866 651 5766
"""
