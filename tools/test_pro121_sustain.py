"""Whole-session evidence must remain consistent past the sample boundary."""
import unittest
from pro121_sustain import coverage


LOG = """pro121-guard: 1 900 0 0 0
pro121-coverage: 0 2 1 1 0 0 1 1 16 0 0 0 0 10 12
pro121-coverage: 1 2 1 1 0 0 1 1 32 0 0 0 0 15 20
pro121-coverage: 2 4 2 2 0 0 2 3 48 0 0 0 0 13 14
deskd: exited frames=4 fb_bytes=96
pro121-drag-total: 2 3 1 500 770 800
pro121-drag-us: 10 30 40 80 60
"""


def score(text):
    scan = dict(launch=dict(attempts=2, rectangles=1, rows=[dict(status='control')]),
                intersections=[], uncertain=[])
    return coverage(text, scan, [[0,3,3,0,0,4,2]], 100, 400, True)


class Sustain(unittest.TestCase):
    def test_proof(self):
        result = score(LOG)
        self.assertTrue(result['released_after_motion'])
        self.assertEqual(result['total_us'], 80)
        self.assertEqual(result['phases']['sustained']['strips'], 3)
        no_release = score(LOG.replace('1 500 770 800','0 500 770 0'))
        self.assertFalse(no_release['released_after_motion'])

    def test_gaps(self):
        for old, new in [('900 0 0 0','900 1 0 0'), ('900 0 0 0','900 0 1 0'),
                         ('900 0 0 0','900 0 0 1'), ('900','600'),
                         ('fb_bytes=96','fb_bytes=100'), ('1 32','1 28'),
                         ('2 4 2 2','2 4 2 1'), ('3 48 0','3 48 1'),
                         ('500 770 800','399 770 800'), ('80 60','80 39'),
                         ('10 30 40','10 30 41'), ('2 3 1 500','2 1 1 500')]:
            with self.subTest(old=old,new=new), self.assertRaises(ValueError):
                score(LOG.replace(old,new,1))
