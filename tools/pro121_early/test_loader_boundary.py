"""Independent checks of the two post-loader mask reads and ordering model."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from loader_boundary import NORMAL, OBSERVE, QUEUED, interleave, model, observe

STRONG = dict(closed=True, ingress=True, ordered=True)


class BoundaryTests(unittest.TestCase):
    def test_all_interleavings(self):
        for command in NORMAL, QUEUED:
            # Also check using direct interval comparisons independent of
            # the event state machine. Either sampled busy bit must reject.
            count = 0
            for history in interleave(command):
                count += 1
                self.assertEqual(tuple(k for k in history if k in command), command)
                self.assertEqual(tuple(k for k in history if k in OBSERVE), OBSERVE)
                at = history.index
                stop = "accepted" if command == QUEUED else "complete"
                busy = any(at("issue") < at(ci) < at(stop) for ci in ("ci0", "ci1"))
                if command == QUEUED:
                    busy |= any(at("tag") < at(act) < at("complete") for act in ("act0", "act1"))
                result = observe(history, closed=False, ingress=False, ordered=False)
                self.assertEqual(result is None, busy or at("submit") > at("use"))
            self.assertEqual(count, math.comb(len(command) + len(OBSERVE), len(command)))

    def test_queued_command_already_accepted(self):
        # Neither CI sample sees this tag. The second active mask still does.
        events = QUEUED[:4] + OBSERVE[:-2] + QUEUED[4:] + OBSERVE[-2:]
        self.assertIsNone(observe(events, **STRONG))
        self.assertEqual(observe(QUEUED + OBSERVE, **STRONG), "clear")

    def test_last_response_orders_only_prior_posts(self):
        for command in (NORMAL, QUEUED):
            self.assertEqual(observe(command + OBSERVE, closed=True,
                                     ingress=True, ordered=False), "posted")
            # A fresh command after all observations is invisible even
            # with both ordering rules. Complete it before first reuse.
            events = OBSERVE[:-1] + command + ("use",)
            self.assertEqual(observe(events, closed=False, ingress=True, ordered=True), "posted")
            self.assertIsNone(observe(events, **STRONG))

    def test_late_delivery(self):
        # A software cutoff alone does not acknowledge previously posted issues.
        events = ("submit",) + OBSERVE[:6] + ("issue",) + OBSERVE[6:] + NORMAL[2:]
        self.assertEqual(observe(events, closed=True, ingress=False, ordered=True), "active")
        self.assertIsNone(observe(events, **STRONG))

    def test_each_condition_needed_in_this_model(self):
        rows = model()
        self.assertEqual(len(rows), 16)
        for row in rows:
            with self.subTest(case=row):
                safe_control = row["closed"] and row["ingress"] and row["ordered"]
                self.assertEqual(not row["counterexamples"], safe_control)
                self.assertEqual({k for k, n in row["histories"].items() if k != "clear" and n},
                                 set(row["counterexamples"]))
                if safe_control:
                    self.assertGreater(row["histories"]["clear"], 0)


if __name__ == "__main__":
    unittest.main()
