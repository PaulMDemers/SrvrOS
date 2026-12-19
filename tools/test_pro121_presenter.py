import unittest

from pro121_band_trace import layout
from pro121_presenter import CLOCK, LINE, VTOTAL, Guards, Presenter, Strip, Surface, schedule
from pro121_scanline import batch, workloads

# Max observed CPU copy + ordering per strip, plus one microsecond.
COST_US = dict(window_move=[208, 240, 245, 245, 244, 250, 244, 242, 56],
               full=[306, 309, 308, 310, 311, 308, 308, 309, 311, 309, 307, 308, 308, 309, 310, 127])
G = Guards(jitter_ns=74000)


def profile(name):
    geometry = [p for k, p in layout() if k == name]
    return [Strip(p, us*1000) for p, us in zip(geometry, COST_US[name], strict=True)]


def oracle(strips, line, shared):
    # Work backwards from the last permissible finish, independently of
    # the forward earliest-release algorithm. One target for every piece.
    for frame in range(3):
        stop = (VTOTAL*5440000-1)//537-20000
        for b in reversed(strips):
            hazard = batch(b.pieces)
            top = batch(strips[0].pieces).top if shared else hazard.top
            stop = min(stop, ((frame*VTOTAL+top-8-line-1)*5440000-1)//537-20000)
            start = stop-b.cost_ns-74000
            if start < 0 or start*537 < ((frame-1)*VTOTAL+hazard.bottom+2-line)*5440000:
                break
            stop = start
        else:
            return frame
    return None


class PresenterTests(unittest.TestCase):
    def test_backward_oracle_and_strict_guard(self):
        for name, accepted in [('full', (1620, 1071)), ('window_move', (1646, 1646))]:
            strips = profile(name)
            for shared, expected in enumerate(accepted):
                count = 0
                for line in range(VTOTAL):
                    plan = schedule(strips, line, G, bool(shared))
                    self.assertEqual(plan.target if plan else None, oracle(strips, line, shared))
                    if plan:
                        count += 1
                        finish = 0
                        for slot in plan.slots:
                            self.assertGreaterEqual(slot.release_ns, finish)
                            self.assertLessEqual(slot.finish_ns, slot.deadline_ns)
                            finish = slot.finish_ns
                        self.assertLess((finish+20000)*CLOCK, VTOTAL*LINE)
                self.assertEqual(count, expected)

    def test_invalid_and_mismatched_job(self):
        ram = Surface()
        ram.compose(workloads()['full'], 1)
        for line in (-1, True, VTOTAL):
            with self.assertRaises(ValueError):
                Presenter(ram, profile('full'), line, G)
        with self.assertRaises(ValueError):
            Presenter(ram, profile('window_move'), 800, G)
        with self.assertRaises(ValueError):
            Presenter(ram, profile('full')[:-1], 800, G)
        self.assertFalse(any(ram.front))

    def test_completion_control_and_fallback(self):
        ram = Surface()
        ram.compose(workloads()['full'], 1)
        job = Presenter(ram, profile('full'), 1328, G, shared=True)
        self.assertEqual(job.state, 'no_window')
        with self.assertRaises(ValueError):
            job.dispatch(0, 1)
        self.assertFalse(any(ram.front))
        self.assertEqual(ram.fallback('no_window'), 'fallback_no_window')
        self.assertFalse(ram.pending)

    def test_absolute_events_no_drift(self):
        for name, line in [('full', 881), ('window_move', 676)]:
            ram = Surface()
            ram.compose(workloads()[name], 1)
            strips = profile(name)
            job = Presenter(ram, strips, line, G)
            for i, slot in enumerate(job.plan.slots):
                if slot.release_ns:
                    self.assertEqual(job.dispatch(slot.release_ns-1, 1), 'early')
                    self.assertEqual(job.index, i)
                job.dispatch(slot.latest_start_ns if i % 2 else slot.release_ns,
                             strips[i].cost_ns)
            self.assertEqual(job.state, 'scheduled')
            self.assertEqual(ram.front, ram.back)
            self.assertFalse(ram.pending)

    def test_faults_every_position(self):
        for name, line in [('full', 881), ('window_move', 676)]:
            strips = profile(name)
            for index in range(len(strips)):
                for fault in ('late', 'overrun', 'superseded'):
                    ram = Surface()
                    ram.compose(workloads()[name], 1)
                    job = Presenter(ram, strips, line, G)
                    for i, slot in enumerate(job.plan.slots):
                        if i == index:
                            if fault == 'superseded':
                                ram.compose([(0, 0, 1, 1)], 2)
                            job.dispatch(slot.latest_start_ns+(fault == 'late'),
                                         strips[i].cost_ns+(fault == 'overrun'))
                            break
                        job.dispatch(slot.release_ns, strips[i].cost_ns)
                    self.assertEqual(job.state, fault)
                    self.assertEqual(job.index, index+(fault == 'overrun'))
                    self.assertEqual(ram.repair, job.index > 0)
                    with self.assertRaises(ValueError):
                        job.dispatch(slot.latest_start_ns, 1)
                    self.assertTrue(ram.pending)
                    self.assertEqual(ram.fallback('repair'), 'fallback_repair')
                    self.assertEqual(ram.front, ram.back)
                    if fault == 'superseded':
                        self.assertEqual(ram.front[0], 2)
