"""Host-only fourth-tier checks against the compiled delay, wait and strip code."""
from collections import Counter
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_extreme import CAP, LINES, simulate
from pro121_oversize import CANDIDATE, CURRENT, load, replay


def cases():
    # Top and bottom, exact area, one pixel/row beyond and a partly spent
    # presentation. Exercise the third tier after exhausting the allowance.
    for y,w,h,left in [(0,1750,1056,CAP),(544,1750,1056,CAP),(320,1850,1000,4000),
                       (320,1851,1000,CAP),(320,1700,1057,CAP),(320,1600,1000,0)]:
        for period in (998,1000,1002):
            for line in range(LINES):
                yield y,w,h,line,period,CANDIDATE.budget(w,h) or 3000,left


def crosscheck(binary,rows):
    rows = list(rows)
    data = ''.join(' '.join(map(str,row))+'\n' for row in rows)
    output = subprocess.check_output([binary,'--oversize'],input=data,text=True)
    counts = Counter()
    for row,answer in zip(rows,output.splitlines(),strict=True):
        y,w,h,line,period,duration,left = row
        r = simulate((0,y,w,h),duration,line*5440*period,CANDIDATE.budget(w,h),left,period)
        expected = (dict(now=0,limit=2,size=3)[r.action],r.retries,r.first_delay,r.wait,r.line,int(r.hit))
        if (tuple(map(int,answer.split()))!=expected or r.requested>left or
                r.overrun or (r.action=='now' and r.hit)):
            raise AssertionError((row,answer,expected))
        counts[r.action] += 1
    return counts


class Oversize(unittest.TestCase):
    def test_boundaries(self):
        for w,h,reserve in [(1200,800,1650),(1260,912,1800),(1600,1000,2400),
                            (1601,1000,3000),(1850,1000,3000),(1851,1000,0),
                            (1750,1056,3000),(1750,1057,0),(1888,1028,0)]:
            self.assertEqual(CANDIDATE.budget(w,h),reserve)
            self.assertEqual(CURRENT.budget(w,h),0 if reserve==3000 else reserve)

    def test_host_oracle(self):
        source = Path(__file__).resolve().with_name('test_pro121_extreme.c')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'oversize'
            subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror',
                            '-I',source.parents[1]/'kernel/include',source,'-o',exe],check=True)
            counts = crosscheck(exe,cases())
            self.assertEqual(sum(counts.values()),18*LINES)
            self.assertEqual(counts['size'],6*LINES)
            self.assertGreater(counts['limit'],0)

    def test_shared_recheck(self):
        # Update 416. The added wait changes the lines of later small copies.
        def clip(rect,line,us,action=0):
            return dict(rect=rect,line=line,write_us=us,action=action)
        batch = dict(elapsed_us=7706,rectangles=[
            clip((446,86,1636,994),713,2247,3),clip((16,104,96,96),938,11),
            clip((2448,104,96,96),942,11),clip((16,1344,96,96),945,11),
            clip((2448,1344,96,96),949,11)])
        results,elapsed = replay(batch,CANDIDATE)
        self.assertEqual([r.wait for r in results],[3825,0,0,1295,0])
        self.assertEqual(elapsed,7706+3825+1295)
        self.assertFalse(any(r.hit or r.overrun for r in results))
        results,elapsed = replay(batch,CANDIDATE,cap=5000)
        self.assertEqual(results[3].action,'limit')
        self.assertEqual((len(results),elapsed),(5,7706+3825))
        with self.assertRaises(ValueError):
            replay(batch,CANDIDATE,cap=CAP+1)

    def test_late_wake_and_failure(self):
        rect = (0,320,1850,1000)
        for duration in (2999,3000,3001):
            r = simulate(rect,duration,1400*5440000,3000,0)
            self.assertEqual((r.action,r.overrun),('now',duration>3000))
        # A full extra scan reaches a safe line again. A partial scan
        # lands inside the box. Neither may obtain another wait.
        for jitter,action in [(16675,'now'),(8000,'limit')]:
            r = simulate(rect,3000,500*5440000,3000,CAP,jitter=jitter)
            self.assertEqual((r.action,r.retries),(action,1))
            self.assertLessEqual(r.requested,CAP)
            self.assertGreater(r.wait,CAP)
        r = simulate(rect,3000,1400*5440000,3000,CAP,bad_probes=9)
        self.assertEqual((r.action,r.retries,r.requested),('limit',8,160))

    def test_reject_wrong_log(self):
        with self.assertRaises(ValueError):
            load(Path(__file__))
