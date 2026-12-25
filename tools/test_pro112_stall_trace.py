"""Synthetic timestamps and voltages only. No module-specific limits."""
import io
import unittest

from pro112_stall_trace import analyze, HEADER


def samples():
    # Each progress edge is bracketed by samples ten time units apart.
    return [[i*10, int(i == 1 or i == 13), int(4 <= i <= 6), int(i >= 11),
             *([0]*3 if 5 <= i <= 10 else [100]*3)] for i in range(15)]


def trace(rows, **settings):
    options = dict(error_uv=1, limits_uv=[5, 6, 7], time_error_ns=2, max_gap_ns=14)
    options.update(settings)
    stream = io.StringIO(",".join(HEADER)+"\n"+"\n".join(",".join(map(str, row)) for row in rows))
    return analyze(stream, **options)


class StallTrace(unittest.TestCase):
    def test_bounds_from_last_progress(self):
        result = trace(samples())
        self.assertEqual(result["last_progress_ns"], [8, 22])
        self.assertEqual(result["trigger_ns"], [28, 42])
        self.assertEqual(result["progress_to_trigger_max_ns"], 34)
        self.assertEqual(result["resumed_ns"], [118, 132])
        self.assertEqual(result["progress_to_resume_max_ns"], 124)
        self.assertEqual(result["max_gap_upper_ns"], 14)
        self.assertEqual(result["final_joint_samples"],
                         dict(first_ns=50, last_ns=100, separation_min_ns=46, from_last_progress_max_ns=44))
        for key in ("continuous_off_proven", "independent_stall_exit_proven", "full_reset_proven"):
            self.assertIs(result[key], False)

    def test_joint_only_through_last_sample(self):
        for col, limit in enumerate((5, 6, 7), 4):
            for sign in (-1, 1):
                rows = samples()
                rows[8][col] = sign*limit
                result = trace(rows)
                self.assertEqual(result["joint_low_runs"], 2)
                self.assertEqual(result["final_joint_samples"]["separation_min_ns"], 6)
                self.assertEqual(trace(rows, error_uv=0)["joint_low_runs"], 1)
                rows[9][col] = 100
                self.assertEqual(trace(rows)["final_joint_samples"]["separation_min_ns"], 0)
                rows[10][col] = 100
                self.assertIsNone(trace(rows)["final_joint_samples"])

    def test_incomplete_or_ambiguous(self):
        for i, j, v in ((0, 4, 0), (1, 1, 0), (3, 2, 1), (4, 1, 1), (5, 1, 1),
                        (5, 2, 0), (8, 2, 1), (7, 3, 1), (12, 3, 0), (12, 1, 1),
                        (13, 6, 0), (14, 5, 0), (6, 2, 2), (8, 0, 70), (9, 0, 91),
                        (9, 5, "nan"), (9, 4, "0.1")):
            rows = samples()
            rows[i][j] = v
            with self.subTest(row=i, col=j), self.assertRaises(ValueError):
                trace(rows)
        for rows in ([], samples()[:-1], samples()[:8], samples()[1:]):
            with self.assertRaises(ValueError):
                trace(rows)

    def test_inter_sample_rebound(self):
        # Scale timestamps to microseconds. Measurements can permit a
        # hidden excursion on any one channel, even during a long plateau.
        rows = samples()
        for row in rows:
            row[0] *= 1000
            row[4:] = [v * 10 for v in row[4:]]
        settings = dict(limits_uv=[701]*3, error_uv=1, time_error_ns=2000,
                        max_gap_ns=14000, required_dwell_ns=46000, max_slew_uv_per_us=[100]*3)
        result = trace(rows, **settings)
        self.assertTrue(result["conditional_dwell"]["meets_dwell_if_bounds_valid"])
        self.assertFalse(result["continuous_off_proven"])
        self.assertFalse(result["independent_stall_exit_proven"])
        self.assertFalse(trace(rows, **dict(settings, required_dwell_ns=46001))
                         ["conditional_dwell"]["meets_dwell_if_bounds_valid"])
        for col in range(3):
            rates = [100]*3
            rates[col] += 1
            partial = trace(rows, **dict(settings, max_slew_uv_per_us=rates))
            self.assertEqual(partial["conditional_dwell"]["final_bounded_span_ns"], 0)
            rows[8][col+4] = -1
            partial = trace(rows, **settings)
            self.assertEqual(partial["conditional_dwell"]["final_bounded_span_ns"], 6000)
            rows[8][col+4] = 0
        with self.assertRaises(ValueError):
            trace(rows, **dict(settings, max_slew_uv_per_us=[70]*3))

    def test_external_deadlines_include_uncertainty(self):
        rows = samples()
        for row in rows:
            row[0] *= 1000
            row[4:] = [v * 10 for v in row[4:]]
        bounds = [34000, 16000, 44000, 124000]
        settings = dict(limits_uv=[701]*3, error_uv=1, time_error_ns=2000, max_gap_ns=14000,
                        required_dwell_ns=46000, max_slew_uv_per_us=[100]*3, recovery_limits_ns=bounds)
        report = trace(rows, **settings)
        self.assertEqual(report["recovery_timing"]["pulse_min_ns"], 16000)
        self.assertFalse(report["independent_stall_exit_proven"])
        for i, change in enumerate((-1, 1, -1, -1)):
            tighter = bounds.copy()
            tighter[i] += change
            with self.subTest(i=i), self.assertRaises(ValueError):
                trace(rows, **dict(settings, recovery_limits_ns=tighter))
        with self.assertRaisesRegex(ValueError, "low interval too short"):
            trace(rows, **dict(settings, required_dwell_ns=46001))
        with self.assertRaises(ValueError):
            trace(rows, recovery_limits_ns=bounds)
        rows[4][4:] = [0]*3
        with self.assertRaisesRegex(ValueError, "overlaps trigger"):
            trace(rows, **settings)

    def test_measurement_uncertainty(self):
        for options in (dict(max_slew_uv_per_us=[1]*3), dict(required_dwell_ns=10),
                        dict(max_slew_uv_per_us=[1, 2, 0], required_dwell_ns=10),
                        dict(time_error_ns=5, max_gap_ns=20), dict(error_uv=-1),
                        dict(time_error_ns=-1), dict(max_gap_ns=13), dict(limits_uv=[1, 1]),
                        dict(limits_uv=[3, 3, 0])):
            with self.subTest(options=options), self.assertRaises(ValueError):
                trace(samples(), **options)
