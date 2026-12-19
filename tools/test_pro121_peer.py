import unittest

from pro121_peer import check


def capture(simulated=False):
    values = '0 0 0 0 0 0 0 0 0' if simulated else (
        '8100100 0 0 8150000 0 8150000 4075000 8150000 4075000')
    rows = [f'pro121-c3-row: {n} 3020 {values}' for n in range(1, 33)]
    cfg = 0 if simulated else 1032
    rows.extend(f'pro121-c3-peer: id={i} armed=32 done=32 waits=32 early=0 before={cfg} after={cfg}'
                for i in (1, 2, 3))
    rows.append(f'pro121-c3: v=1 synthetic={int(simulated)} bsp=active hint=16 hold_us=3000 '
                'rounds=32 fault=0 policy_writes=0')
    return rows


class Peer(unittest.TestCase):
    def test_scope(self):
        result = check(capture(), False)
        self.assertEqual(result['c3_percent'], dict(bsp_core0=0, package=0, ap1_core0=0,
                                                   ap2_core1=50, ap3_core1=50))
        self.assertNotIn('c3_percent', check(capture(True), True))
        with self.assertRaises(ValueError):
            check(capture(True), False)

    def test_reject(self):
        for old,new in [('32 3020','31 3020'), ('3020','2999'), ('3020','20001'),
                        ('4075000','8150001'), ('8100100','1'), ('8100100 0 0','8100100 0 9100100'),
                        ('id=3','id=2'), ('done=32','done=30'), ('early=0','early=3'),
                        ('after=1032','after=0'), ('fault=0','fault=1'), ('bsp=active','bsp=idle')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check([line.replace(old,new) for line in capture()], False)
        with self.assertRaises(ValueError):
            check(capture()[1:], False)
        with self.assertRaises(ValueError):
            check([s.replace('3020 0','3020 1') for s in capture(True)], True)
