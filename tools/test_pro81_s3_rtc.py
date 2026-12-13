import struct
import unittest
from unittest.mock import patch

from pro81_s3_rtc import (
    ACCESS_STAGES, PNOT_STAGES, POST_STAGES, RTC_AIE_OFF, RTC_RD_TIME, RTC_WKALM_SET, STAGES,
    WAK_STAGES, restore_candidate,
    restore_inactive_alarm,
)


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
        for offset, name in enumerate(POST_STAGES):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(30 + offset)), name)

    def test_wak_markers_have_distinct_decoding(self):
        report = self.report("tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50")
        for offset, name in enumerate(WAK_STAGES):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(30 + offset)), name)
        invalid = report.replace("wak_tag_base=0x50", "wak_tag_base=0x10")
        self.assertIsNone(restore_candidate(invalid, self.release, self.before, self.observed(51)))
        self.assertIsNone(restore_candidate(report, self.release, self.before, self.observed(21)))

    def test_wak_access_markers_wrap_and_skip_original_alarm(self):
        report = self.report("tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50 access_tag_base=0x20")
        for second, name in zip((*range(30, 60), *range(20, 30)), ACCESS_STAGES, strict=True):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(second)), name)
        invalid = report.replace("access_tag_base=0x20", "access_tag_base=0x10")
        self.assertIsNone(restore_candidate(invalid, self.release, self.before, self.observed(25)))
        for alarm in (self.before, self.observed(8), self.observed(25, enabled=True)):
            self.assertIsNone(restore_candidate(report, self.release, self.before, alarm))

    def test_gnvs_access_fields_and_directions_decode_individually(self):
        report = self.report(
            "tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50 access_tag_base=0x20 gnvs_tag_base=0x00")
        seconds = (*range(30, 60), *range(20, 30), *range(9))
        for second, name in zip(seconds, STAGES, strict=True):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(second)), name)
        invalid = report.replace("gnvs_tag_base=0x00", "gnvs_tag_base=0x10")
        self.assertIsNone(restore_candidate(invalid, self.release, self.before, self.observed(0)))
        for alarm in (self.before, self.observed(9), self.observed(0, enabled=True)):
            self.assertIsNone(restore_candidate(report, self.release, self.before, alarm))

    def test_gnvs_group_preserves_an_original_single_digit_alarm(self):
        report = self.report(
            "tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50 access_tag_base=0x10 gnvs_tag_base=0x20"
        ).replace("original_second=0x16", "original_second=0x06")
        before = self.observed(6)
        self.assertEqual(restore_candidate(report, self.release, before, self.observed(21)),
                         "wak-gnvs-p80d-write")
        self.assertIsNone(restore_candidate(report, self.release, before, self.observed(1)))
        self.assertIsNone(restore_candidate(report, self.release, before, self.observed(29)))

    def test_pnot_layout_keeps_legacy_gnvs_values_distinct(self):
        tags = ("tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50 "
                "access_tag_base=0x20 gnvs_tag_base=0x00")
        report = self.report(f"{tags} layout=pnot")
        seconds = (*range(30, 60), *range(20, 30), *range(10))
        for second, name in zip(seconds, PNOT_STAGES, strict=True):
            with self.subTest(stage=name):
                self.assertEqual(restore_candidate(report, self.release, self.before,
                                                       self.observed(second)), name)
        self.assertEqual(restore_candidate(report, self.release, self.before, self.observed(5)),
                         "wak-pnot-sleep-failed")
        self.assertEqual(restore_candidate(self.report(tags), self.release, self.before,
                                           self.observed(5)), "wak-gnvs-pwrs-write")
        self.assertIsNone(restore_candidate(self.report(f"{tags} layout=unknown"), self.release,
                                            self.before, self.observed(5)))

    def test_tcnt_read_label_preserves_the_prior_refused_checkpoint(self):
        tags = ("tag_base=0x30 post_tag_base=0x40 wak_tag_base=0x50 "
                "access_tag_base=0x20 gnvs_tag_base=0x00")
        for layout, expected in (("pnot", "wak-gnvs-tcnt-read-refused"),
                                 ("pnot-tcnt", "wak-gnvs-tcnt-read")):
            report = self.report(f"{tags} layout={layout}")
            self.assertEqual(restore_candidate(report, self.release, self.before, self.observed(0)),
                             expected)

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

    def test_restore_programs_hardware_then_disables_alarm(self):
        def ioctl(_device, request, data=None, *_args):
            if request == RTC_RD_TIME:
                data[:] = struct.pack("=9i", 0, 38, 22, 28, 10, 126, 0, 0, 0)
            if request == RTC_WKALM_SET:
                self.assertEqual(struct.unpack("=BB2x9i", data)[:8],
                                 (1, 0, 16, 21, 18, 29, 10, 126))

        with patch("pro81_s3_rtc.inactive_alarm", return_value=True), \
             patch("pro81_s3_rtc.read_alarm", return_value=self.before), \
             patch("pro81_s3_rtc.fcntl.ioctl", side_effect=ioctl) as calls:
            self.assertTrue(restore_inactive_alarm(3, self.before))
            self.assertEqual([call.args[1] for call in calls.call_args_list],
                             [RTC_RD_TIME, RTC_WKALM_SET, RTC_AIE_OFF])

    def test_restore_disables_alarm_after_programming_error(self):
        def ioctl(_device, request, data=None, *_args):
            if request == RTC_RD_TIME:
                data[:] = struct.pack("=9i", 0, 38, 22, 28, 10, 126, 0, 0, 0)
            if request == RTC_WKALM_SET:
                raise OSError("programming failed")

        with patch("pro81_s3_rtc.inactive_alarm", return_value=True), \
             patch("pro81_s3_rtc.fcntl.ioctl", side_effect=ioctl) as calls:
            with self.assertRaises(OSError):
                restore_inactive_alarm(3, self.before)
            self.assertEqual(calls.call_args.args, (3, RTC_AIE_OFF))


if __name__ == "__main__":
    unittest.main()
