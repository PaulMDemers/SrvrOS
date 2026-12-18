import unittest

from pro121_deadline import HZ, MAX, NS, TICK_NS, Queue, VirtualCPU, trial
from test_pro121_presenter import profile

T = HZ//100


class DeadlineTests(unittest.TestCase):
    def test_tick_first_and_no_extra_service(self):
        q = Queue()
        t = q.arm(TICK_NS, TICK_NS+74000)
        self.assertFalse(q.take(t, T))
        self.assertIs(q.interrupt(T, user=True), t)
        self.assertTrue(q.take(t, T))
        self.assertFalse(q.take(t, T))
        for i in range(1, 10):
            due = TICK_NS+i*1000000
            ticket = q.arm(due, due+100)
            self.assertEqual(q.comparator, q.at(due))
            self.assertIs(q.interrupt(q.comparator), ticket)
            self.assertTrue(q.take(ticket, q.now))
        self.assertEqual(q.services, [(1, T, 'user')])
        self.assertEqual(q.network, [1])
        self.assertEqual(q.usb_eligible, [1])
        q.interrupt(2*T)
        self.assertEqual(q.services[-1], (2, 2*T, 'kernel'))

    def test_stale_interrupts_cancellation_and_teardown(self):
        q = Queue()
        old = q.arm(1000, 2000)
        self.assertTrue(q.cancel(old))
        t = q.arm(3000, 4000)
        self.assertIsNone(q.interrupt(old.due))
        self.assertEqual(q.comparator, t.due)
        self.assertIs(q.interrupt(t.due), t)
        self.assertTrue(q.cancel(t))
        self.assertFalse(q.take(t, t.due))
        new = q.arm(3000, 5000)
        self.assertFalse(q.cancel(t))
        self.assertIs(q.ready, new)
        self.assertEqual(q.comparator, T)
        q.restore()
        self.assertFalse(q.take(new, new.due))
        self.assertIsNone(q.interrupt(new.due))
        with self.assertRaises(ValueError):
            q.arm(6000, 7000)
        q.interrupt(T)
        self.assertEqual(q.comparator, 2*T)
        self.assertEqual(q.usb_eligible, [1])

    def test_missed_ticks_coalesce_without_poll_burst(self):
        q = Queue()
        t = q.arm(TICK_NS, 10*TICK_NS)
        self.assertIsNone(q.interrupt(5*T+7))
        self.assertEqual((q.ticks, q.missed, q.comparator), (5, 4, 6*T))
        self.assertFalse(q.take(t, q.now))
        self.assertEqual(q.mode, 'tick_only')
        q.interrupt(5*T+8)
        q.interrupt(6*T)
        self.assertEqual(q.usb_eligible, [5, 6])
        self.assertEqual(q.network, [5, 6])
        self.assertEqual(len(q.services), 2)

    def test_fractional_frequency_phase_does_not_walk(self):
        hz = 2699999123
        epoch = 42177987
        q = Queue(hz, epoch)
        for n in range(1, 10001):
            expected = epoch+(n*hz+99)//100
            self.assertEqual(q.comparator, expected)
            q.interrupt(expected-1)
            self.assertEqual(q.ticks, n-1)
            q.interrupt(expected+n%100)
            self.assertEqual(q.ticks, n)
        self.assertEqual(q.missed, 0)
        self.assertEqual(q.network, list(range(1, 10001)))
        self.assertEqual(q.usb_eligible, q.network)

    def test_capacity_invalid_and_expired(self):
        q = Queue()
        for due, latest in [(-1, 2), (True, 2), (100, 10), (MAX, MAX)]:
            with self.assertRaises(ValueError):
                q.arm(due, latest)
        with self.assertRaises(ValueError):
            Queue(epoch=MAX-T+1)
        with self.assertRaises(ValueError):
            VirtualCPU(TICK_NS)
        t = q.arm(100, 150)
        with self.assertRaises(ValueError):
            q.arm(60, 200)
        self.assertIs(q.interrupt(t.due), t)
        with self.assertRaises(ValueError):
            q.interrupt(t.due-1)
        self.assertFalse(q.take(t, t.latest+1))
        self.assertEqual(q.comparator, T)
        with self.assertRaises(ValueError):
            q.arm(1, 10)

    def test_long_shared_stream_matches_periodic_reference(self):
        q = Queue()
        for n in range(1, 10001):
            due = (n-1)*TICK_NS+(n*131071) % TICK_NS
            ticket = q.arm(due, due+50000)
            if n % 3 == 0:
                q.cancel(ticket)
            q.interrupt(ticket.due)
            if n % 3:
                self.assertTrue(q.take(ticket, ticket.due))
            self.assertEqual(q.comparator, n*T)
            q.interrupt(n*T, user=bool(n % 2))
        self.assertEqual(q.services, [(n, n*T, 'user' if n % 2 else 'kernel')
                                     for n in range(1, 10001)])
        self.assertEqual(q.usb_eligible, list(range(1, 10001)))
        self.assertEqual(q.network, q.usb_eligible)

    def test_release_rounds_up_deadline_down(self):
        q = Queue()
        t = q.arm(1, 11)
        self.assertEqual((t.due, t.latest), (3, 29))
        q.interrupt(2)
        self.assertIsNone(q.ready)
        q.interrupt(3)
        self.assertTrue(q.take(t, 29))

    def test_preemptible_copy_and_delayed_start(self):
        cpu = VirtualCPU(50000)
        cpu.advance(T-27000)
        cpu.spend(100000)
        self.assertEqual(cpu.q.services, [(1, T, 'user')])
        self.assertEqual(cpu.q.now, T-27000+150000*HZ//NS)
        strips = profile('full')
        costs = [s.cost_ns-1000 for s in strips]
        for latency, expected in [(50000, 'scheduled'), (260000, 'late')]:
            result, _ = trial('full', strips, costs, 881, 0, latency, 20000, False)
            self.assertEqual(result, expected)
        self.assertEqual(trial('full', strips, costs, 1328, 0, 0, 0, True), ('no_window', 0))
