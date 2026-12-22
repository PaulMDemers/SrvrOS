import unittest

from pro121_deadline_result import DELAYS, parse


def fixture():
    lines = ['KVM deadline fixture','caps 1 2 0','timeout recovered','tick 23 220000 92']
    at = 30000
    for i,delay in enumerate(DELAYS*2):
        due = at+delay
        lines.append(f'sample {i} {i+3} {at} {due} {due+1} {due+2} {due+3} {at//10000} {(due+3)//10000}')
        at = due+4
    return lines+['PASS restored']


class Delivery(unittest.TestCase):
    def test_projection(self):
        r = parse('\n'.join(fixture()))
        self.assertEqual(r['mean_tick_us'],10000)
        self.assertEqual(r['loaded']['projected_within_3500us'],13)
        self.assertEqual(r['idle']['resume_error_us']['maximum'],3)

    def test_refusals(self):
        rows = fixture()
        for bad in (rows[:-1],rows[:3]+rows[4:],rows+[rows[-1]]):
            with self.assertRaises(ValueError):
                parse('\n'.join(bad))
        for i,bad in ((2,'timeout'),(3,'tick 23 180000 92'),(3,'tick 23 220000 0'),
                      (4,rows[5]),(4,rows[4].replace('31001','30999')),
                      (4,rows[4].replace('31002','31004')),
                      (4,rows[4].replace(' 3 ',' 1 '))):
            with self.assertRaises(ValueError):
                parse('\n'.join(rows[:i]+[bad]+rows[i+1:]))
