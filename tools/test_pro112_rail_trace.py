"""Synthetic scope samples only. Values are not card reset limits."""
import io
import unittest

from pro112_rail_trace import analyze


def trace(samples, **overrides):
    options = dict(residual_start_s=3, end_s=5, max_gap_s=1, error_v=.02, limits_v=(.2, .2))
    options.update(overrides)
    return analyze(io.StringIO(samples), **options)


DATA = """time_s,wake_v,wlan_v,bt_v
-2,3,3,3
-1,3,3,3
0,3,3,3
1,0,2,3
2,0,.2,2
3,0,.1,.12
4,0,.03,.02
5,0,-.01,.01
6,3,3,3
"""


class RailTraceTests(unittest.TestCase):
    def test_sample_timing_uncertainty(self):
        report = trace(DATA, max_gap_s=1.25, time_error_s=.125)
        self.assertEqual(report["max_gap_upper_s"], 1.25)
        joint = report["both_rails_below_limits"]
        self.assertEqual(joint["final_run_first_sample_latest_s"], 3.125)
        self.assertEqual(joint["longest_sample_separation_min_s"], 1.75)
        self.assertEqual(joint["final_sample_separation_min_s"], 1.75)
        self.assertIsNone(trace(DATA)["both_rails_below_limits"]["final_sample_separation_min_s"])
        self.assertEqual(trace(DATA, time_error_s=0)["both_rails_below_limits"]["final_sample_separation_min_s"], 2)
        for error in (-1, float("nan"), float("inf"), .126):
            with self.subTest(error=error), self.assertRaises(ValueError):
                trace(DATA, max_gap_s=1.25, time_error_s=error)
        with self.assertRaisesRegex(ValueError, "truncated"):
            trace(DATA.split("6,3")[0], max_gap_s=1.25, time_error_s=.125)

    def test_joint_timing_rebound(self):
        rows = DATA.splitlines()
        for rebound in (4, 5):
            data = rows[0] + ",reset_v\n" + "\n".join(
                f"{row},{3 if t < 1 or t == rebound else 0}" for t, row in enumerate(rows[1:], -2))
            report = trace(data, max_gap_s=1.5, time_error_s=.25, reset_limit_v=.2)
            self.assertEqual(report["both_rails_below_limits"]["final_sample_separation_min_s"], 1.5)
            joint = report["both_rails_and_reset_below_limits"]
            if rebound == 4:
                self.assertEqual(joint["final_sample_separation_min_s"], 0)
                self.assertEqual(joint["final_run_first_sample_latest_s"], 5.25)
            else:
                self.assertEqual(joint["longest_sample_separation_min_s"], .5)
                self.assertIsNone(joint["final_sample_separation_min_s"])
                self.assertIsNone(joint["final_run_first_sample_latest_s"])

    def test_staggered_discharge_and_excluded_restart(self):
        result = trace(DATA)
        wake, wlan, bt = result["channels"].values()
        self.assertEqual(wake["fall_90_to_10_s"], [0, 1])
        self.assertEqual(wlan["first_10_s"], [1, 2])
        self.assertEqual(bt["first_10_s"], [2, 3])
        self.assertEqual(bt["fall_90_to_10_s"], [0, 2])
        self.assertEqual(wlan["residual_range_v"], [-.01, .1])
        self.assertAlmostEqual(bt["residual_abs_upper_v"], .14)
        self.assertEqual(result["both_rails_below_limits"]["longest_interval_s"], [3, 5])

    def test_missing_limits_and_optional_reset(self):
        rows = DATA.splitlines()
        data = rows[0] + ",reset_v\n" + "\n".join(s + ",3" for s in rows[1:])
        report = trace(data, limits_v=None)
        self.assertIsNone(report["both_rails_below_limits"])
        self.assertIsNone(report["channels"]["reset_v"]["first_90_s"])

    def test_joint_reset_observation(self):
        lines = DATA.splitlines()
        def with_reset(samples):
            return lines[0] + ",reset_v\n" + "\n".join(
                f"{row},{v}" for row, v in zip(lines[1:], samples, strict=True))
        for levels, expected in (([3, 3, 3, 0, 0, 0, .19, 0, 3], (2, 0, 0)),
                                 ([3, 3, 3, 3, 3, 3, 0, 0, 3], (1, 1, 1)),
                                 ([3, 3, 3, 0, 0, 0, 0, 3, 3], (1, 1, None)),
                                 ([3, 3, 3, 0, 0, 3, 3, 3, 3], (0, None, None))):
            data = with_reset(levels)
            report = trace(data, reset_limit_v=.2)
            self.assertEqual(report["both_rails_below_limits"]["final_span_s"], 2)
            joint = report["both_rails_and_reset_below_limits"]
            self.assertEqual((joint["runs"], joint["longest_span_s"], joint["final_span_s"]), expected)
            self.assertIsNone(trace(data)["both_rails_and_reset_below_limits"])
        with self.assertRaises(ValueError):
            trace(DATA, reset_limit_v=.2)
        with self.assertRaises(ValueError):
            trace(data, reset_limit_v=.2, limits_v=None)
        for limit in (0, -1, float("nan"), float("inf")):
            with self.assertRaises(ValueError):
                trace(data, reset_limit_v=limit)

    def test_rebound_splits_span(self):
        result = trace(DATA.replace("4,0,.03", "4,0,2.9"))
        self.assertEqual(result["channels"]["wlan_v"]["peak_after_first_10_v"], 2.9)
        joint = result["both_rails_below_limits"]
        self.assertEqual((joint["runs"], joint["longest_span_s"], joint["final_run_start_s"]), (2, 0, 5))

    def test_no_joint_low_and_voltage_uncertainty(self):
        data = DATA.replace("3,0,.1,.12", "3,0,.1,3").replace("4,0,.03", "4,0,.19").replace("5,0,-.01", "5,0,-.19")
        result = trace(data)["both_rails_below_limits"]
        self.assertEqual(result["runs"], 0)
        self.assertIsNone(result["longest_span_s"])
        self.assertEqual(trace(data, error_v=0)["both_rails_below_limits"]["runs"], 1)

    def test_incomplete_fall(self):
        result = trace(DATA.replace(",.12\n", ",1\n").replace(",.02\n", ",1\n").replace(",.01\n", ",1\n"))
        self.assertIsNone(result["channels"]["bt_v"]["fall_90_to_10_s"])
        self.assertEqual(result["channels"]["bt_v"]["residual_range_v"], [1, 1])

    def test_reject_bad_samples(self):
        for bad in ("", DATA.replace("wake_v", "status"), DATA.replace("3,0,.1,.12\n", ""),
                    DATA.replace("2,0,.2", "1,0,.2"), DATA.replace("2,0,.2", "0,0,.2"),
                    DATA.replace(".12", "nan"), DATA.replace(".12", "inf"), DATA.replace(".12", ""),
                    DATA.replace("3,0,.1,", "3,0,"), DATA.replace("-1,3", "-1,0"),
                    DATA.replace("-2,3,3,3\n", ""), DATA.split("5,0")[0]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                trace(bad)

    def test_reject_bad_settings(self):
        for args in (dict(error_v=-1), dict(end_s=3), dict(end_s=9), dict(limits_v=(.1,)),
                     dict(limits_v=(0,.1)), dict(max_gap_s=float("inf")), dict(residual_start_s=4.9)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                trace(DATA, **args)
