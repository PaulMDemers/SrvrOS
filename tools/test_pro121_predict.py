import unittest

from pro121_deadline import TICK_NS, TickGuard, trial
from pro121_presenter import schedule
from pro121_scanline import VTOTAL, batch
from test_pro121_presenter import G, profile


def backward(extents, line, phase, shared):
    # Latest possible placements, independent of the forward planner.
    # At 268.5 MHz one line lasts exactly 5440000/537 ns.
    def before(lines):
        return (lines*5440000-1)//537-20000

    for frame in range(3):
        limit = before(VTOTAL)
        for top, bottom, duration in reversed(extents):
            deadline = frame*VTOTAL+(extents[0][0] if shared else top)-8-line-1
            end = min(limit, before(deadline))
            tick = ((phase+end)//TICK_NS)*TICK_NS-phase
            if end-duration < tick+50000:
                end = tick-1
            limit = end-duration
            opening = (frame-1)*VTOTAL+bottom+2-line
            if limit < 0 or limit*537 < opening*5440000:
                break
        else:
            return frame
    return None


class PredictionTests(unittest.TestCase):
    def test_boundary_and_invalid_reservations(self):
        reserve = TickGuard(TICK_NS-100000)
        self.assertEqual(reserve(0, 99999), 0)
        self.assertEqual(reserve(0, 100000), 150000)
        self.assertEqual(reserve(100000, 1), 150000)
        self.assertEqual(reserve(149999, 1), 150000)
        self.assertEqual(reserve(150000, 1), 150000)
        self.assertEqual(reserve(TICK_NS+100000, 1), TICK_NS+150000)
        self.assertIsNone(reserve(0, TICK_NS-50000))
        for phase in (-1, True, TICK_NS):
            with self.assertRaises(ValueError):
                TickGuard(phase)
        with self.assertRaises(ValueError):
            TickGuard(0, TICK_NS)
        with self.assertRaises(ValueError):
            schedule(profile('full'), 881, G, reserve=lambda start, duration: start-1)

    def test_backward_feasibility_and_exclusion(self):
        for name in ('window_move', 'full'):
            strips = profile(name)
            extents = [(batch(s.pieces).top, batch(s.pieces).bottom, s.cost_ns+74000)
                       for s in strips]
            for phase in (6000000, TICK_NS-1000):
                for shared in (True, False):
                    for line in range(VTOTAL):
                        p = schedule(strips, line, G, shared, reserve=TickGuard(phase))
                        self.assertEqual(p.target if p else None,
                                         backward(extents, line, phase, shared))
                        if p:
                            for slot in p.slots:
                                tick = (slot.release_ns+phase)//TICK_NS*TICK_NS
                                self.assertGreaterEqual(slot.release_ns+phase, tick+50000)
                                self.assertLess(slot.finish_ns+phase, tick+TICK_NS)

    def test_collision_recovery_and_early_refusal(self):
        strips = profile('full')
        costs = [s.cost_ns-1000 for s in strips]
        def run(line, phase, tick_cost, shared=False, predict=True):
            return trial('full', strips, costs, line, phase, 50000, tick_cost,
                         shared, predict=predict)
        self.assertEqual(run(881, 9999000, 50000, predict=False), ('late', 0))
        self.assertEqual(run(881, 9999000, 50000), ('scheduled', 16))
        self.assertEqual(run(1593, 9999000, 50000), ('tick_conflict', 0))
        self.assertEqual(run(586, 9999000, 50000, True), ('tick_conflict', 0))
        # Prediction is not authorization if actual service exceeds the guard.
        self.assertEqual(run(881, 9999000, 100000), ('late', 0))
