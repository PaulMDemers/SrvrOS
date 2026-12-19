import unittest
from pro121_all import check


class AllCore(unittest.TestCase):
    def test_native(self):
        rows = [f'pro121-all-row: {i} 984010 10000 1 1000000 10040 '
                '27000000 24300000 27100000 24300000 27100000 26000000 27100000 26000000 '
                '2700000 13500000 0 0' for i in range(1, 5)]
        rows.append('pro121-all: synthetic=0 period=62500 proof=999990 rtc=6 timer=5 '
                    'rounds=4 fault=0 restored=1 pass=1')
        result = check(rows, False)['residency_pct']
        self.assertEqual(result['core0_apic0_c3'], 90)
        self.assertAlmostEqual(result['core1_apic2_c3'], 26000/271, places=5)
        self.assertEqual((result['package_c2'], result['package_c3']), (10, 50))
        for old, new in [('984010', '900000'), ('10000 1 ', '10000 2 '), ('10000 1 ', '10000 3 '),
                         ('10040', '20001'), ('1000000 ', '994000 '), ('27100000', '26999999'),
                         ('26000000', '27200000'), ('13500000', '26000000'), ('rtc=6', 'rtc=5'),
                         ('timer=5', 'timer=6'), ('fault=0', 'fault=3'), ('restored=1', 'restored=0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check([line.replace(old, new) for line in rows], False)
        for bad in (rows[1:], rows[:2]+rows[1:2]+rows[3:], rows[::-1]):
            with self.assertRaises(ValueError):
                check(bad, False)

    def test_vm(self):
        rows = [f'pro121-all-row: {i} 984010 10000 1 1000000 10040' + ' 0'*12 for i in range(1, 5)]
        rows.append('pro121-all-row: 5 984010 15990 2 1000000 16030' + ' 0'*12)
        rows.append('pro121-all: synthetic=1 period=625000 proof=999990 rtc=7 timer=5 '
                    'rounds=5 fault=0 restored=1 pass=1')
        self.assertIsNone(check(rows, True)['residency_pct'])
        with self.assertRaises(ValueError):
            check(rows, False)
        for old, new in [('15990 2', '15990 1'), ('15990', '15991'), (' 0 0', ' 1 0')]:
            with self.assertRaises(ValueError):
                check([line.replace(old, new) for line in rows], True)
