import unittest

from pro81_drag_report import analyze


START = "ehci-snb-disp: release=0123456789abcdef phase=startup workspace=1"
END = "ehci-snb-disp: release=0123456789abcdef phase=final result=REFUSED"
GAP = "pro81-gap: up=11 down=16 lifts=0 multi=0 moves=4 malformed=0 max_us=10000"


def sample(*polls, gap=GAP, tail=False):
    events = [f"pro81-release: drag={i+1} poll_us={t} moved=1 snap=0" for i, t in enumerate(polls)]
    return "\n".join([START, *events,
        f"pro81-drag: starts={len(events)} releases={len(events)} cancels=0 outside=0 active=0",
        "pro81-buttons: edges=4 omitted=0" if tail else "pro81-buttons: edges=4 omitted=1",
        "pro81-button: us=10000 report=1 contacts=1 raw=1 logical=1",
        "pro81-button: us=100000 report=11 contacts=1 raw=0 logical=0", gap,
        "pro81-button: us=146000 report=16 contacts=1 raw=1 logical=1",
        "pro81-button: us=148000 report=17 contacts=1 raw=0 logical=0" if tail else "", END])


class DragReportTests(unittest.TestCase):
    def test_held_contact_and_motion(self):
        data = analyze(sample(108000))
        event, = data["captures"][0]["events"]
        self.assertEqual(event["poll_minus_raw_us"], 8000)
        self.assertEqual(event["interval"]["next_down_us"], 46000)
        self.assertEqual(event["interval"]["samples"], 4)
        self.assertEqual(event["interval"]["gap"]["moves"], 4)
        self.assertEqual(data["buttons"]["omitted"], 1)

    def test_legacy_and_missing_reports(self):
        events = analyze(sample(99900, 180000, gap=""))["captures"][0]["events"]
        self.assertEqual(events[0]["poll_minus_raw_us"], -100)
        self.assertNotIn("gap", events[0]["interval"])
        self.assertEqual(events[1]["match"], "unmatched")

    def test_ambiguous_or_reused_edges(self):
        for data in (sample(124000, tail=True), sample(100001, 100002)):
            for event in analyze(data)["captures"][0]["events"]:
                self.assertEqual(event["match"], "ambiguous")

    def test_operator_marker_preserves_capture_state(self):
        mark = "pro81-mark: pass=1 drag=1 active=0 left=0 us=109000"
        report = sample(108000).replace(END, mark + "\n" + END)
        self.assertEqual(analyze(report)["marks"], [
            {"pass": 1, "drag": 1, "active": 0, "left": 0, "us": 109000}])

    def test_secondary_button_does_not_match(self):
        result = analyze(sample(100000).replace("logical=1", "logical=2"))
        self.assertEqual(result["captures"][0]["events"][0]["match"], "unmatched")

    def test_corrupt_or_mixed_traces(self):
        for old, new in [("up=11", "up=12"), ("moves=4", "moves=5"), ("omitted=1", "omitted=0"),
                         ("releases=1", "releases=2"), (END, END.replace("abcdef", "aaaaaa"))]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(sample(100000).replace(old, new))


if __name__ == "__main__":
    unittest.main()
