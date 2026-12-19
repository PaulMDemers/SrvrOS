import unittest

from pro121_deadline import TICK_NS, TickGuard, VirtualCPU
from pro121_jitter import delays, execute, rotate, sweep
from pro121_presenter import Presenter, Slot, Surface, schedule
from pro121_regions import Guards
from pro121_scanline import workloads
from test_pro121_presenter import profile


class JitterTests(unittest.TestCase):
    def test_variable_service_and_phase_zero(self):
        cpu = VirtualCPU((200000, 20000))
        q = cpu.q
        slot = Slot(100000, 400000, 600000, 700000)
        # A 200 us tick steals 100 us from dispatch at phase zero.
        self.assertIsNone(cpu.execute(TICK_NS, slot, 263000, 200000))
        self.assertEqual(cpu.execute(2*TICK_NS, slot, 263000, 200000), (363000, 200000))
        self.assertIsNone(cpu.execute(3*TICK_NS, slot, 263000, 200000))
        self.assertEqual(q.usb_eligible, [1, 2, 3])
        self.assertEqual(q.network, [1, 2, 3])
        for bad in ((), (-1,), (0, TICK_NS)):
            with self.assertRaises(ValueError):
                VirtualCPU(bad)

    def test_cycle_rounding_at_observed_maximum(self):
        # 1 ns is 2.7 cycles. Rounding up at release and down at
        # admission leaves less than 263 us on this fractional phase.
        for release, budget, accepted in [(0, 263000, True), (1, 263000, False),
                                          (1, 264000, True)]:
            cpu = VirtualCPU((20000, 50000))
            slot = Slot(release, release+budget, 500000, 600000)
            timing = cpu.execute(0, slot, 263000, 100000)
            self.assertEqual(timing is not None, accepted)

    def test_trace_integrity_and_rotation(self):
        rows = [dict(load=k, wake=1, ready=i, resume_us=2, fire=i+3)
                for k in ('idle', 'active') for i in range(24)]
        traces = delays(dict(samples=rows))
        self.assertEqual(rotate(traces['active'], 23)[:3], (25000, 2000, 3000))
        rows[-1]['fire'] += 1
        with self.assertRaises(ValueError):
            delays(dict(samples=rows))
        with self.assertRaises(ValueError):
            delays(dict(samples=rows[:-1]))

    def test_full_ram_equivalence_and_fault_repair(self):
        strips = profile('full')
        costs = [s.cost_ns-1000 for s in strips]
        for fault in (None, 0, 7, 15):
            ram = Surface()
            ram.compose(workloads()['full'], 1)
            job = Presenter(ram, strips, 881, Guards(jitter_ns=300000),
                            reserve=TickGuard(0, 250000))
            jitter = [500000 if i == fault else (26000 if i%2 else 263000)
                      for i in range(len(strips))]
            ticks = (200000, 50000, 100000)
            outcome, copied, _ = execute(job.plan, 0, costs, jitter, ticks)
            cpu = VirtualCPU(ticks)
            for slot, d, c in zip(job.plan.slots, jitter, costs):
                timing = cpu.execute(TICK_NS, slot, d, c)
                if timing is None:
                    break
                job.dispatch(*timing)
            self.assertEqual(copied, job.index)
            if fault is None:
                self.assertEqual((outcome, job.state), ('scheduled', 'scheduled'))
            else:
                self.assertEqual((outcome, copied), ('late', fault))
                self.assertTrue(ram.pending)
                ram.fallback('repair')
            self.assertEqual(ram.front, ram.back)

    def test_deadline_boundary(self):
        strips = profile('window_move')
        costs = [s.cost_ns-1000 for s in strips]
        p = schedule(strips, 226, Guards(jitter_ns=300000), reserve=TickGuard(0, 250000))
        self.assertEqual(execute(p, 0, costs, [300000], (200000,))[0], 'scheduled')
        self.assertEqual(execute(p, 0, costs, [300001], (200000,))[:2], ('late', 0))
        report = sweep([('window_move', strips, 226, costs)],
                       {'active': (263000, 45000)}, 300, 250)
        self.assertEqual(report['totals']['admitted'], 24)
        self.assertEqual(report['totals']['scheduled'], 192)
        self.assertEqual(report['totals']['late'], 0)
