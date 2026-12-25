import unittest

from pro112_aer_clear import (ABORT, ADVISORY, CARD, CHECKS, LOG, PLAN, PORT,
                              profile, simulate, w1c)

CE, UE = (CARD, 0x110), (CARD, 0x104)
READY = dict(owner=True, fenced=True, saved=True)


class Clearing(unittest.TestCase):
    def run_model(self, rp=0x10, **kw):
        result = simulate(rp, **{**READY, **kw})
        for key in ("physical_writes", "attachment", "dma_grant", "native_clear_qualified",
                    "fresh_event_proven", "retry"):
            self.assertFalse(result[key])
        self.assertEqual(result["simulated_attempts"], list(PLAN[:len(result["simulated_attempts"])]))
        return result

    def test_admission(self):
        for key in READY:
            for value in (False, None, 1):
                result = self.run_model(**{key: value})
                self.assertEqual(result["outcome"], "refused")
                self.assertFalse(result["simulated_attempts"])
        with self.assertRaises(ValueError):
            self.run_model(0x12)

    def test_width_target_and_side_effects(self):
        self.assertEqual(PLAN, (("02:00.0", 0x110, 32, 0x2000), ("02:00.0", 0x104, 32, 0x8000)))
        for rp in (0x10, 0x11):
            bank = profile(rp)
            original = bank.copy()
            for device, offset, width, mask in PLAN:
                for bad in ((PORT, offset, width, mask), (CARD, offset, 16, mask),
                            (CARD, offset, width, mask | 1), (CARD, 4, width, mask),
                            (CARD, 0xb4, width, mask), (CARD, 0x118, width, mask)):
                    with self.assertRaises(ValueError):
                        w1c(bank, bad)
                w1c(bank, (device, offset, width, mask))
            self.assertEqual(bank, {**original, UE: 0, CE: 0})
            result = self.run_model(rp)
            self.assertEqual(result["outcome"], "clear_at_samples")
            self.assertEqual(result["simulated_attempts"], list(PLAN))

    def test_failed_reads_and_drift_at_every_boundary(self):
        for rp in (0x10, 0x11):
            for phase, count in zip(CHECKS, (0, 0, 1, 1, 2, 2, 2)):
                for key, old in profile(rp).items():
                    for value in (None, 0xffffffff, old ^ 0x40):
                        if count == 2 and key[0] == CARD and key[1] in LOG and value == old ^ 0x40:
                            continue
                        result = self.run_model(rp, changes={phase: {key: value}})
                        self.assertEqual(result["outcome"], "stop_" + phase, (key, value))
                        self.assertEqual(len(result["simulated_attempts"]), count)

    def test_uncertain_completion_is_terminal(self):
        for step, count in (("ce", 1), ("ue", 2)):
            for applied in (False, True):
                result = self.run_model(lost=(step, applied))
                self.assertEqual(result["outcome"], "uncertain_" + step)
                self.assertEqual(len(result["simulated_attempts"]), count)
                self.assertEqual(result[step] == 0, applied)

    def test_racing_flags(self):
        for step, op in (("ce", ADVISORY), ("ue", ABORT)):
            for bit in range(32):
                flag = 1 << bit
                result = self.run_model(changes={"race_" + step: {(CARD, op[1]): flag}})
                if flag == op[3]:
                    # A second event coalesces with an already-set bit.
                    self.assertEqual(result, self.run_model())
                else:
                    self.assertEqual(result[step], flag)
                    self.assertEqual(result["outcome"], "stop_after_" + step)
            for phase in ("after_" + step, "hold", "exit"):
                result = self.run_model(changes={phase: {(CARD, op[1]): op[3]}})
                self.assertEqual(result["outcome"], "stop_" + phase)
        self.assertEqual(self.run_model(changes={"race_ue": {CE: 0x2000}})["outcome"], "stop_after_ue")

    def test_log_retirement_and_status_summary(self):
        retired = {(CARD, offset): 0 for offset in LOG}
        retired[CARD, 0x118] = 0xa0
        self.assertEqual(self.run_model(changes={"after_ue": retired})["outcome"], "clear_at_samples")
        self.assertEqual(self.run_model(changes={"after_ce": retired})["outcome"], "stop_after_ce")
        for key, value in (((CARD, 4), 0x00100402), ((CARD, 0xb4), 0x103c10),
                           ((CARD, 4), 0x08100406), ((CARD, 0xb4), 0x323c10)):
            self.assertEqual(self.run_model(changes={"before_ue": {key: value}})["outcome"],
                             "stop_before_ue")
