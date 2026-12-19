"""Offline controls for the Pro native processor receipt."""
import unittest
from pro121_efi_report import check_park


class CpuReceipt(unittest.TestCase):
    def test_native(self):
        rows = ['bcm43602-pin: installed=1', 'observed=1 fenced=1 domain_verified=0 live_allowed=0']
        rows += ['translation=0 root_present=1', 'list_running=1 receive_running=1 issued_or_active=0'] * 2
        rows += [f'pro121-ap: slot={i} id={i} signature=198356 rounds=32 state=2 fault=0 '
                 'ready_us=9 worst_us=11 stop_us=4' for i in range(1, 4)]
        rows += ['pro121-cpu: v=1 bsp=0 signature=198356 mask=15 limit_us=20000 pass=1 policy_writes=0']
        check_park(rows, rows, True, False)
        for old, new in [('installed=1','installed=0'), ('translation=0','translation=1'),
                         ('fenced=1','fenced=0'), ('receive_running=1','receive_running=0'),
                         ('id=2','id=1'), ('rounds=32','rounds=31'), ('state=2','state=1'),
                         ('fault=0','fault=1'), ('worst_us=11','worst_us=20001'),
                         ('198356','198357'), ('pass=1','pass=0'), ('bsp=0','bsp=1')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                edited = [s.replace(old, new) for s in rows]
                check_park(edited, edited, True, False)
        with self.assertRaises(ValueError):
            check_park(rows, rows + rows[-1:], True, False)
        with self.assertRaises(ValueError):
            check_park(rows, rows, False, False)
        refusal = ['pro121-cpu: refused=1 correlated=0 published=0']
        check_park(refusal, refusal, False, True)
