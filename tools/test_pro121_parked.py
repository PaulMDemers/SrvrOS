import unittest
from pro121_parked import measure


def fixture():
    rows = []
    for i in range(10):
        t = (i*4000000+500000)*2700
        fields = [i, i*4000000+500000, 400*i+50, (2**32-100+196608*i)%2**32, 1032,
                  1, i*400, i*400, 0, t, t+100, 0, 0, t//2, 0, t//4, 0, 0]
        rows.append('pro121-idle: '+' '.join(map(str, fields)))
    return rows+['pro121-residency: v=1 synthetic=1 samples=10 parked=1 shift=14 mask=127 writes=0']


class Parked(unittest.TestCase):
    def test_wrap(self):
        m = measure(fixture(), True)
        self.assertEqual((m['seconds'],m['enters'],m['package_W']),(36,3600,3))
        self.assertEqual(m['residency_pct']['core0_c7'],50)
        self.assertEqual(m['residency_pct']['package_c3'],25)

    def test_fail_closed(self):
        with self.assertRaises(ValueError):
            measure(fixture())
        for index,value in [(0,4),(1,1),(2,4),(3,2**31),(4,0),(5,2),(6,0),(7,2),
                            (8,5),(9,0),(10,2**63),(13,0),(14,2**62),(15,0)]:
            rows = fixture()
            row = rows[3].split()
            row[index+1] = str(value)
            rows[3] = ' '.join(row)
            with self.subTest(index=index), self.assertRaises(ValueError):
                measure(rows, True)
        for key in ('parked=1','samples=10','shift=14','writes=0'):
            rows = fixture()
            rows[-1] = rows[-1].replace(key,'bad')
            with self.assertRaises(ValueError):
                measure(rows, True)
