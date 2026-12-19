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


class Cycles(unittest.TestCase):
    def test_repeated_wakes(self):
        from pro121_cpu_wake import check_cycles
        rows = ['pro121-cpu-wake-row: cmd=33 elapsed=0 pending=0 fired=0 finish=16000 irq=1 tsc=0 c3=0']
        rows.extend(f'pro121-cpu-wake-row: cmd={i} elapsed=10000 pending=1 fired=0 '
                    f'finish=16000 irq={i-32} tsc=27000000 c3=24300000' for i in range(34, 66))
        rows.append('pro121-cpu-wake: synthetic=0 period=62500 restored=1 pass=1')
        result = check_cycles(rows, False)
        self.assertEqual((result['rounds'], result['c3_percent'], result['c3_nonzero']), (32, 90, 32))
        zero = [r.replace('24300000', '0') for r in rows]
        self.assertEqual(check_cycles(zero, False)['c3_percent'], 0)
        vm = [r.replace('27000000', '0').replace('synthetic=0 period=62500',
                                                'synthetic=1 period=625000') for r in zero]
        self.assertIsNone(check_cycles(vm, True)['c3_percent'])
        with self.assertRaises(ValueError):
            check_cycles(vm, False)
        for bad in (rows[:-1], rows[1:], rows + rows[-1:], rows[:31] + rows[30:31] + rows[32:]):
            with self.assertRaises(ValueError):
                check_cycles(bad, False)
        for old, new in [('cmd=65', 'cmd=64'), ('irq=33', 'irq=32'), ('fired=0', 'fired=1'),
                         ('pending=1', 'pending=0'), ('10000', '11001'), ('16000', '14000'),
                         ('27000000', '0'), ('24300000', '27000001'), ('restored=1', 'restored=0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_cycles([r.replace(old, new) for r in rows], False)

    def test_sibling(self):
        from pro121_cpu_wake import check_pair
        rows = ['pro121-cpu-wake-row: cmd=33 elapsed=0 pending=0 fired=0 finish=16000 irq=1 tsc=0 c3=0']
        rows.extend(f'pro121-cpu-wake-row: cmd={i} elapsed=10000 pending=1 fired=0 '
                    f'finish=16000 irq={i-32} tsc=27000000 c3=24300000' for i in range(34, 66))
        rows.extend(f'pro121-cpu-wake-peer: seq={i} tsc=27100000 c3=24300000' for i in range(1, 33))
        rows.extend(['pro121-cpu-wake-pair: id=1 armed=32 done=32 waits=32 early=0',
                     'pro121-cpu-wake: synthetic=0 period=62500 restored=1 pass=1'])
        result = check_pair(rows, False)
        self.assertEqual(result['c3_percent'], 90)
        self.assertAlmostEqual(result['sibling_c3_percent'], 100*243/271, places=5)
        self.assertEqual(result['sibling_c3_nonzero'], 32)
        for old, new in [('seq=32', 'seq=31'), ('27100000', '26999999'),
                         ('27100000', '54000001'), ('24300000', '28000000'),
                         ('id=1', 'id=2'), ('early=0', 'early=1'), ('waits=32', 'waits=31'),
                         ('armed=32', 'armed=31'), ('done=32', 'done=31')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_pair([r.replace(old, new) for r in rows], False)
        for bad in [rows[:33]+rows[34:], rows[:33]+rows[-1:], rows+rows[-2:]]:
            with self.assertRaises(ValueError):
                check_pair(bad, False)


class RTC(unittest.TestCase):
    def test_independent_source(self):
        from pro121_cpu_wake import check_rtc
        rows = [
            'pro121-rtc: low=65536 high=0 b=2 owned=1 loss_test=0 edges=4 first=1000000 '
            'age=992020 gap=1000020 post=999980 lvt=65776 clean=1',
            'pro121-cpu-wake-row: cmd=33 elapsed=0 pending=0 fired=0 finish=16000 irq=1 tsc=0 c3=0',
            'pro121-cpu-wake-row: cmd=34 elapsed=8000 pending=1 fired=0 finish=16001 irq=1 tsc=21600000 c3=21000000',
            'pro121-cpu-wake-peer: seq=1 tsc=21700000 c3=21000000',
            'pro121-cpu-wake-pair: id=1 armed=1 done=1 waits=1 early=0',
            'pro121-cpu-wake: synthetic=0 period=62500 restored=1 pass=1']
        self.assertEqual(check_rtc(rows, False)['wake_us'], 8000)
        for old, new in [('low=65536','low=0'), ('b=2','b=18'), ('edges=4','edges=3'),
                         ('first=1000000','first=0'), ('gap=1000020','gap=1000021'),
                         ('age=992020','age=0'), ('post=999980','post=1020000'),
                         ('lvt=65776','lvt=240'), ('clean=1','clean=0'), ('irq=1','irq=2'),
                         ('pending=1','pending=0'), ('fired=0','fired=1'),
                         ('16001','19000'), ('21700000','0'), ('early=0','early=1'),
                         ('restored=1','restored=0'), ('synthetic=0','synthetic=1')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_rtc([r.replace(old,new) for r in rows], False)
        with self.assertRaises(ValueError):
            check_rtc(rows[1:], False)
