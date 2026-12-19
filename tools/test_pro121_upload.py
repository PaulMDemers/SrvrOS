import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_scanline import workloads
from pro121_upload import analyze, stamp, compare


def fixture():
    lines = ['pro121-blit: v=1 active=1 valid=1 clean=1 count=54 dropped=0 writes=0 schedule=0']
    samples = []

    def point(t):
        line = t*537//5440
        frame = (line+46)//1646
        return f'{t} {t+1} {line%1646} {frame} {frame}'

    for n in range(24):
        start = 16590+n*360000
        t = start+3
        for rect in list(workloads().values())[n%4]:
            x, y, w, h = rect
            end = t+[8, 8, 950, 4500][n%4]
            lines.append(f'pro121-blit: {len(lines)-1} {x} {y} {w} {h} {point(t)} {point(end)}')
            t = end+4
        samples.append(dict(n=n, start=start, copy=t-start, kind=n%4))
    return '\n'.join(lines), samples


class UploadTests(unittest.TestCase):
    def test_native_adapter(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'observer'
            subprocess.run([os.environ.get('CC','cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-Ikernel/include', 'tools/test_pro121_upload.c', '-o', exe],
                           cwd=Path(__file__).resolve().parents[1], check=True)
            subprocess.run([exe], check=True)

    def test_pairs(self):
        report = analyze(*fixture())
        self.assertEqual(report['matched'], 54)
        self.assertFalse(report['unqualified'] or report['unknown_batches'])
        self.assertTrue(report['batches'][3]['intersects_band'])
        self.assertFalse(report['live_scheduling_allowed'])

    def test_separate_edges(self):
        a = stamp([10,11,1598,2,2])
        b = stamp([20,21,1599,3,3])
        self.assertTrue(compare(a,b)['nominal_consistent'])
        self.assertEqual(compare(a,b)['lines'], 1)
        c = stamp([30,31,1645,3,3])
        d = stamp([40,41,0,3,3])
        self.assertEqual(compare(c,d)['lines'], 1)
        self.assertFalse(compare(b,c)['nominal_consistent'])
        for point in ([20,21,1599,2,3], [20,80,1599,3,3], [20000,20001,1,4,4]):
            self.assertIsNone(compare(a,stamp(point))['nominal_consistent'])

    def test_refusals(self):
        log, samples = fixture()
        for old, new in [('clean=1','clean=0'),('dropped=0','dropped=1'),('count=54','count=53'),
                         ('1200 800','1200 799'), ('16593 16594','16594 16593'),
                         ('schedule=0','schedule=1'), ('valid=1','valid=0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(log.replace(old,new,1),samples)
        samples[0]['copy']=2
        with self.assertRaises(ValueError):
            analyze(log,samples)
