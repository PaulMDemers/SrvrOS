import unittest
from pro121_cpu_wake import check


class Wake(unittest.TestCase):
    def test_sources_and_bounds(self):
        rows = [
            'pro121-cpu-wake-row: cmd=33 elapsed=0 pending=0 fired=0 finish=16000 irq=1',
            'pro121-cpu-wake-row: cmd=34 elapsed=3000 pending=0 fired=1 finish=10000 irq=2',
            'pro121-cpu-wake-row: cmd=35 elapsed=10000 pending=1 fired=0 finish=16000 irq=3',
            'pro121-cpu-wake: synthetic=0 period=62500 restored=1 pass=1']
        self.assertEqual(check(rows, False)['timer_us'], 10000)
        with self.assertRaises(ValueError):
            check(rows, True)
        for bad in (rows[1:], rows[::-1], rows + rows[:1]):
            with self.assertRaises(ValueError):
                check(bad, False)
        for i, old, new in [(0,'16000','0'), (1,'3000','6611'), (1,'fired=1','fired=0'),
                            (1,'pending=0','pending=1'), (1,'10000','13000'),
                            (2,'pending=1','pending=0'), (2,'fired=0','fired=1'),
                            (2,'10000','11001'), (2,'16000','11000'), (2,'irq=3','irq=2'),
                            (3,'62500','625000'), (3,'restored=1','restored=0'),
                            (3,'pass=1','pass=0')]:
            bad = rows.copy()
            bad[i] = bad[i].replace(old, new)
            with self.subTest(i=i, old=old), self.assertRaises(ValueError):
                check(bad, False)
