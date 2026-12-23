"""Compare the Pro host model with compiled retry, delay and strip logic."""
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_extreme import CAP, EXTREME, LINES, budget, launch, load, slowdown, stream


def cases():
    # Edges, measured extremes, exact area, taller than allowed and older tiers.
    for y,w,h in [(0,1538,1040),(560,1538,1040),(320,1630,980),(320,1138,1034),
                  (80,1600,1000),(80,1601,1000),(100,1100,1041),(320,1224,908),(320,1152,832)]:
        for period in (998,1000,1002):
            for line in range(LINES):
                yield y,w,h,line,period,budget(w,h) or EXTREME,CAP


def crosscheck(binary,rows):
    rows = list(rows)
    data = ''.join(' '.join(map(str,row))+'\n' for row in rows)
    answers = subprocess.check_output([binary],text=True,input=data).splitlines()
    counts = {}
    for row,answer in zip(rows,answers,strict=True):
        y,w,h,line,period,duration,cap = row
        r = launch((0,y,w,h),duration,line*5440*period,cap,period)
        expected = (dict(now=0,limit=2,size=3)[r.action],r.retries,r.first_delay,r.wait,r.line,int(r.hit))
        if tuple(map(int,answer.split()))!=expected or r.wait>CAP or r.overrun or (r.action=='now' and r.hit):
            raise AssertionError((row,answer,expected))
        counts[r.action] = counts.get(r.action,0)+1
    return counts


class Extreme(unittest.TestCase):
    def test_thresholds(self):
        for w,h,us in [(1200,800,1650),(1201,800,1800),(1260,912,1800),(1261,912,2400),
                       (1000,913,2400),(1600,1000,2400),(1601,1000,0),
                       (1538,1040,2400),(1539,1040,0),(1000,1041,0)]:
            self.assertEqual(budget(w,h),us)
            self.assertEqual(budget(w,h,False),0 if us==2400 else us)
        for rect in [(0,0,0,1),(1,0,2560,800),(0,561,1538,1040),(-1,0,1,1)]:
            with self.assertRaises(ValueError):
                launch(rect,1800,0)
        with self.assertRaises(ValueError):
            launch((0,0,1538,1040),2400,0,10001)

    def test_kernel_and_desktop(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'extreme'
            subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror',
                            '-I',root/'kernel/include',Path(__file__).with_suffix('.c'),'-o',exe],check=True)
            counts = crosscheck(exe,cases())
            self.assertEqual(sum(counts.values()),9*3*LINES)
            self.assertEqual(counts['size'],6*LINES)
            self.assertGreater(counts['limit'],0)

    def test_late_and_failed_probes(self):
        rect = (0,320,1538,1040)
        # Delay by a whole extra scan. The retry still conflicts and
        # cannot request another wait after the deadline.
        late = launch(rect,2400,320*5440000,jitter=16675,bad_probes=1)
        self.assertEqual((late.action,late.retries),('limit',1))
        stale = launch(rect,2400,1500*5440000,bad_probes=9)
        self.assertEqual((stale.action,stale.retries),('limit',8))
        for us in (2399,2400,2401):
            r = launch(rect,us,1500*5440000)
            self.assertEqual(r.action,'now')
            self.assertEqual(r.overrun,us>2400)

    def test_measured_extreme(self):
        row = dict(rect=(0,320,1630,980),line=1138,write_us=2153)
        self.assertEqual(slowdown([row],10)['overruns'],0)
        self.assertEqual(slowdown([row],12)['overruns'],1)
        self.assertEqual(slowdown([row],12)['peak_us'],2412)

    def test_reversals_and_final_position(self):
        a,b = (128,160),(431,266)
        events = [(i*10000,*(a if i%2 else b)) for i in range(161)]
        for cap in (0,6000,CAP):
            for adaptive in (False,True):
                counts,ages,stop = stream(a,events,320,cap,4795,1388,adaptive=adaptive)
                self.assertEqual(len(events),len(ages)+counts['coalesced']+counts['unchanged'])
                self.assertEqual(counts['admitted_hits'],0)
                self.assertLessEqual(counts['max_wait'],CAP)
                self.assertGreaterEqual(stop,0)
        # A burst larger than one input batch must drain without losing the tail.
        counts,_,_ = stream(a,[(0,*b)]*64+[(0,*a)],0,CAP,4795,1388)
        self.assertEqual((counts['draws'],counts['unchanged'],counts['coalesced']),(2,1,62))

    def test_evidence_identity(self):
        with self.assertRaises(ValueError):
            load(Path(__file__))
