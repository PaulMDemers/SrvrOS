import unittest
from dataclasses import replace

from pro121_glide_retry import (Move, attempt, deliver, image, phases, simulate, trace,
                                ACTIVE, STOP, STRIDE, VTOTAL)
from test_pro121_glide import motion


class Retry(unittest.TestCase):
    def setUp(self):
        self.m = Move(1,144,100,5000,950,13,1045)

    def test_all_phases(self):
        for line in range(VTOTAL):
            m = replace(self.m,line=line)
            r = attempt(m,'target',final=True)
            self.assertEqual(r.outcome,'fit')
            self.assertLessEqual(r.attempts,1)
            self.assertLessEqual(r.delay,STOP)
            self.assertTrue(all(v>=1090 or v<157 for v in phases(m,r.delay)))
            active = attempt(m,'target',final=False)
            self.assertLessEqual(active.delay,ACTIVE)
            self.assertLessEqual(active.attempts,1)

    def test_cancel_and_late(self):
        t = attempt(self.m,'target',final=False).delay
        self.assertGreater(t,0)
        for replacement in (0,t-1,t):
            r = attempt(self.m,'target',final=False,replacement=replacement)
            self.assertEqual(r.outcome,'superseded')
            with self.assertRaises(ValueError):
                deliver(bytearray(8*STRIDE),r)
        self.assertEqual(attempt(replace(self.m,cost=10000),'target',final=True).outcome,'late')
        self.assertEqual(attempt(self.m,'target',final=False,lag=8000).outcome,'pending')

    def test_no_read_and_interrupted_delivery(self):
        r = attempt(self.m,'target',final=True,lost=True)
        self.assertEqual((r.outcome,r.delay),('fallback',STOP))
        self.assertEqual(attempt(self.m,'target',final=True,lag=30000).outcome,'fallback')
        old = image(replace(self.m,generation=0))
        for i in range(8):
            front = bytearray(old)
            self.assertEqual(deliver(front,r,interrupt=i,repair=False),'pending_repair')
            self.assertNotEqual(front,image(self.m))
            self.assertEqual(front[i*STRIDE:],old[i*STRIDE:])
            self.assertEqual(deliver(front,r,interrupt=i),'repair')
            self.assertEqual(front,image(self.m))

    def test_trajectory(self):
        seq = trace(motion())
        for policy in ('tick','target'):
            r = simulate(seq,policy,lost=True)
            self.assertEqual(r['verified_stops'],96)
            self.assertEqual(r['all_stops']['fallback'],48)
            self.assertEqual(r['last_x'],128)
        with self.assertRaises(ValueError):
            trace(motion(vm=True))
        with self.assertRaises(ValueError):
            attempt(self.m,'target',final=True,lag=-1)
