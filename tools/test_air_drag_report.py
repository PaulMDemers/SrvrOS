import unittest
from air_drag_report import analyze, longest_drag_run

GOOD = """desktop-home: starting deskd; Ctrl+Alt+Esc returns to monitor
desktop-drag: intervals=600 over_25ms=0 max_us=17160
desktop-drag-trace: requests=610 ranges=1 stalls=0 dropped=0
desktop-drag-range: first=4 last=604 moves=601 first_us=140000 last_us=10140000
desktop-motion: cursor_frames=605 drag_frames=601
deskd: exited frames=610 fb_bytes=123
intel-desktop-trace: session=1 requests=610 noops=0 exceptions=1 dropped=0
intel-desktop-gap: seq=2 delta=3 prev_us=54000 start_us=56000 arm_us=62000 latch_us=104000 tiles=102
intel-desktop-pace: fast=609 slow=2 acks=611 masks=2 polling=0 fallback=0
intel-desktop: v=1 step=9 sessions=1 frames=610 retired=611 front=2 bound=0 active=0 fault=0 released=1
desktop-home: returned complete=yes; Home remains mounted
"""


class TestReport(unittest.TestCase):
    def test_pause_preserves_shorter_run_and_fails_whole_drag(self):
        paused = GOOD.replace("seq=2 delta=3", "seq=602 delta=19")
        report = analyze(paused)
        self.assertFalse(report["drag_lock"])
        self.assertEqual(report["longest_one_refresh_drag"], dict(first=4, last=601, intervals=597))
        for change in (("dropped=0", "dropped=1"), ("released=1", "released=0"),
                       ("last=604", "last=605")):
            self.assertIsNone(analyze(paused.replace(*change))["longest_one_refresh_drag"])

    def test_unchanged_request_and_separate_drags(self):
        ranges = [dict(first=2, last=7, moves=6), dict(first=8, last=10, moves=3)]
        gaps = [dict(seq=3, delta=0, latch_us=0), dict(seq=7, delta=1, latch_us=100)]
        self.assertEqual(longest_drag_run(ranges, gaps), dict(first=4, last=7, intervals=3))
        gaps[0].update(delta=2, latch_us=50)
        self.assertEqual(longest_drag_run(ranges, gaps), dict(first=3, last=7, intervals=4))

    def test_idle_and_reopen(self):
        result = analyze(GOOD.replace("seq=2 ", "seq=10 ") + GOOD)
        self.assertTrue(result["drag_lock"])
        self.assertEqual(result["outside_drag_exceptions"], 1)

    def test_idle_before_press_and_one_refresh_delay(self):
        first = GOOD.replace("seq=2 ", "seq=4 ").replace("start_us=56000 arm_us=62000", "start_us=93000 arm_us=97500")
        result = analyze(first)
        self.assertTrue(result["drag_lock"])
        self.assertEqual(result["first_move_exceptions"][0]["delta"], 3)
        late = GOOD.replace("seq=2 delta=3", "seq=5 delta=1").replace("over_25ms=0", "over_25ms=1")
        result = analyze(late)
        self.assertFalse(result["drag_lock"])
        self.assertFalse(result["drag_exceptions"])
        self.assertEqual(len(result["single_refresh_delays"]), 1)

    def test_late(self):
        late = GOOD.replace("stalls=0", "stalls=1").replace("seq=2 ", "seq=5 ").replace(
            "desktop-motion:", "desktop-drag-stall: seq=5 prev_us=54100 poll_us=54300 draw_us=54500 "
            "upload_us=54900 submit_us=55500 end_us=104100\ndesktop-motion:")
        result = analyze(late)
        self.assertFalse(result["drag_lock"])
        self.assertEqual(result["drag_stalls"][0]["durations_us"]["prepare"], 6000)
        self.assertEqual(result["drag_exceptions"][0]["seq"], 5)

    def test_refuse_partial_and_hardware_only_miss(self):
        for before, after in (("seq=2 ", "seq=4 "), ("dropped=0", "dropped=1"),
                              ("last_us=10140000", "last_us=11140000"),
                              ("released=1", "released=0"), ("over_25ms=0", "over_25ms=1"),
                              ("acks=611", "acks=610"), ("frames=610 fb", "frames=609 fb")):
            with self.subTest(before=before):
                self.assertFalse(analyze(GOOD.replace(before, after))["drag_lock"])
        with self.assertRaises(ValueError):
            analyze(GOOD.replace("complete=yes", "complete=no"))


if __name__ == "__main__":
    unittest.main()
