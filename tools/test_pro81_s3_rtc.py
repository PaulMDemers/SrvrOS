import unittest

from pro81_s3_rtc import STAGES, restore_candidate


class RtcTraceTests(unittest.TestCase):
    release = "a5bf27cdc651c8ff"
    before = {"enabled": False, "pending": False, "time": [16, 21, 18]}

    def report(self, tags):
        return (
            f"ehci-lidstate: release={self.release} phase=startup workspace=1\n"
            "pre_sleep_checkpoint=1 lid_closed=1 pts=1 lid_gpe_armed=1\n"
            f"s3-rtc: original_second=0x16 original_minute=0x21 original_hour=0x18 {tags}\n"
        )

    def observed(self, second, **updates):
        return dict(self.before, time=[second, 21, 18], **updates)

    def test_both_groups_and_first_refusal(self):
        report = self.report("tag_base=0x30 post_tag_base=0x40")
        for offset, name in enumerate(STAGES):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(30 + offset)), name)

    def test_legacy_results_keep_their_old_meaning(self):
        report = self.report("tag_base=0x30")
        self.assertEqual(restore_candidate(report, self.release, self.before, self.observed(38)),
                         "apple-wake-method")
        self.assertEqual(restore_candidate(report, self.release, self.before, self.observed(39)),
                         "usb-workspace")
        self.assertIsNone(restore_candidate(report, self.release, self.before, self.observed(40)))

    def test_unrelated_active_and_changed_alarms_are_refused(self):
        report = self.report("tag_base=0x30 post_tag_base=0x40")
        for alarm in (
            self.before, self.observed(52), self.observed(41, enabled=True),
            self.observed(41, pending=True), dict(self.before, time=[41, 22, 18]),
        ):
            with self.subTest(alarm=alarm):
                self.assertIsNone(restore_candidate(report, self.release, self.before, alarm))
        invalid = self.report("tag_base=0x30 post_tag_base=0x10")
        self.assertIsNone(restore_candidate(invalid, self.release, self.before, self.observed(38)))
        self.assertIsNone(restore_candidate(report, "b" + self.release[1:], self.before, self.observed(41)))

    def test_second_group_skips_original_alarm_when_wrapping(self):
        release = "a5bf27cdc651c8fc"
        report = self.report("tag_base=0x50 post_tag_base=0x20").replace(self.release, release)
        self.assertEqual(restore_candidate(report, release, self.before, self.observed(20)),
                         "ehci-pci-entered")


if __name__ == "__main__":
    unittest.main()
