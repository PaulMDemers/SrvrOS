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


class SmcStallTrace(unittest.TestCase):
    def setUp(self):
        self.rows = [[10*i, 0, 0, 0, 100, 100, 100] for i in range(-6, 0)] + samples()
        for row in self.rows:
            row.extend(int(row[0] >= t) for t in (-50, -30, -10))

    def read(self, rows, window=None):
        stream = io.StringIO(",".join(HEADER+["staged", "selected", "decrement"])+"\n"+
                             "\n".join(",".join(map(str, row)) for row in rows))
        return analyze(stream, limits_uv=[5, 6, 7], error_uv=1, time_error_ns=2,
                       max_gap_ns=14, smc_window_ns=window)

    def test_both_origins_and_uncertainty(self):
        report = self.read(self.rows, [76, 104])
        timer = report["smc"]
        self.assertEqual(timer["origins"]["staged"], dict(action_delay_ns=[76, 104], relation="inside"))
        self.assertEqual(timer["origins"]["selected"], dict(action_delay_ns=[56, 84], relation="overlap"))
        self.assertEqual(timer["last_progress_to_action_ns"], [6, 34])
        self.assertEqual(timer["edges_ns"]["decrement"], [-22, -8])
        self.assertFalse(timer["timer_causation_proven"])
        self.assertEqual(self.read(self.rows, [85, 104])["smc"]["origins"]["selected"]["relation"], "outside")
        self.assertIsNone(self.read(self.rows)["smc"]["origins"]["staged"]["relation"])
        self.assertFalse(report["independent_stall_exit_proven"])

    def test_reset_line_can_fall_with_both_supplies_retained(self):
        for row in self.rows:
            row[4:6] = [100, 100]
        report = self.read(self.rows)
        self.assertEqual(report["smc"]["final_low_sample_spans_min_ns"],
                         dict(wlan=None, bt=None, reset=46))
        self.assertIsNone(report["final_joint_samples"])
        self.assertFalse(report["full_reset_proven"])
        self.rows[15][6] = 7  # A rebound or an uncertain voltage breaks the run.
        self.assertEqual(self.read(self.rows)["smc"]["final_low_sample_spans_min_ns"]["reset"], 0)

    def test_ambiguous_or_incomplete(self):
        for col, edge in ((7, -60), (7, -30), (8, -40), (8, -50), (9, 20), (9, 40), (9, 300)):
            rows = [r.copy() for r in self.rows]
            for row in rows:
                row[col] = int(row[0] >= edge)
            with self.subTest(col=col, edge=edge), self.assertRaises(ValueError):
                self.read(rows)
        for i, col, value in ((2, 7, 0), (4, 8, 2), (10, 9, 0), (20, 7, 0)):
            rows = [r.copy() for r in self.rows]
            rows[i][col] = value
            with self.assertRaises(ValueError):
                self.read(rows)
        for window in ((0, 1), (10, 9), (1,), (True, 2)):
            with self.assertRaises(ValueError):
                self.read(self.rows, window)
        with self.assertRaises(ValueError):
            trace(samples(), smc_window_ns=(1, 2))


class Decode(unittest.TestCase):
    def setUp(self):
        # The latches rise at -500, -300 and -100. The last CPU progress
        # edge ends at 200. The trace runs from -600 to 1400.
        self.rows = [[10*i, 0, 0, 0, 100, 100, 100] for i in range(-6, 0)] + samples()
        for row in self.rows:
            row[0] *= 10
            row.extend(int(row[0] >= t) for t in (-500, -300, -100))
        self.decode = [
            "-700 -700 begin - - ok",
            "-594 -588 read NATJ 00 ok",
            "-580 -575 read NATi 0000 ok",
            "-568 -560 read NATJ 00 ok",
            "-550 -540 write NATi 0009 ok",
            "-370 -350 write NATJ 01 ok",
            "-330 -320 read NATJ 01 ok",
            "-304 -285 read NATi 0009 ok",
            "-270 -255 read NATJ 01 ok",
            "-237 -225 read NATJ 01 ok",
            "-215 -205 read NATi 0008 ok",
            "-190 -170 read NATJ 01 ok",
            "1500 1500 end - - ok"]

    def read(self, rows, setting=(1, 9)):
        stream = io.StringIO(",".join(HEADER+["staged", "selected", "decrement"])+"\n"+
                             "\n".join(",".join(map(str, r)) for r in self.rows))
        decode = io.StringIO("start_ns,end_ns,operation,key,raw,status\n"+
                             "\n".join(r.replace(" ", ",") for r in rows))
        return analyze(stream, limits_uv=[5, 6, 7], error_uv=1, time_error_ns=2,
                       max_gap_ns=104, smc_decode=decode, smc_setting=setting)

    def test_decoded_countdown(self):
        report = self.read(self.decode)["smc"]["decode"]
        self.assertEqual(report["interpretations"], {"big": dict(remaining=8, decrease=1)})
        self.assertEqual(report["read_separation_ns"], [66, 103])
        self.assertFalse(report["expiry_verified"])
        self.assertFalse(report["independent_card_reset_proven"])
        little = [r.replace("0009", "0900").replace("0008", "0800") for r in self.decode]
        self.assertIn("little", self.read(little)["smc"]["decode"]["interpretations"])
        ambiguous = [r.replace("0009", "0101").replace("0008", "0001") for r in self.decode]
        self.assertEqual(len(self.read(ambiguous, (1, 257))["smc"]["decode"]["interpretations"]), 2)

    def test_decoder_must_match_both_latches_and_readback(self):
        for i, old, new in ((0, "-700", "-600"), (1, "00", "01"), (2, "0000", "0001"),
                            (4, "0009", "0008"), (4, "-540", "-475"), (5, "-350", "-290"),
                            (6, "01", "02"), (7, "ok", "timeout"), (8, "01", "00"),
                            (9, "-237", "-255"), (10, "0008", "0000"), (10, "0008", "0009"),
                            (10, "0008", "000a"), (10, "0008", "08"), (11, "-170", "-90"),
                            (11, "01", "02"), (12, "1500", "1400")):
            rows = self.decode.copy()
            rows[i] = rows[i].replace(old, new)
            with self.subTest(i=i, new=new), self.assertRaises(ValueError):
                self.read(rows)
        for rows in (self.decode[:-1], self.decode[1:], self.decode+[self.decode[-1]],
                     self.decode[:-1]+["-80 -60 write NATi 0009 ok", self.decode[-1]]):
            with self.assertRaises(ValueError):
                self.read(rows)
        for setting in (None, (1, 8), (2, 9), (1, True), (0, 9)):
            with self.subTest(setting=setting), self.assertRaises(ValueError):
                self.read(self.decode, setting)


class PoweredModule(unittest.TestCase):
    def setUp(self):
        self.rows = samples()
        # A long powered plateau, with a release before renewed progress.
        for row in self.rows:
            row[0] *= 1000
            row[4:6] = [1000, 1000]
            row[6] *= 20
        self.kw = dict(limits_uv=[50, 60, 1401], error_uv=1, time_error_ns=2000,
                       max_gap_ns=14000, max_slew_uv_per_us=[10, 10, 200],
                       reset_envelope_uv=[929, 1071, 929, 1071, 1500], required_dwell_ns=46000)

    def test_powered_pulse(self):
        # A high reset level of 2,000 cannot leave 1,400 of slew margin
        # above 1,500. A pulse width alone therefore cannot pass.
        report = trace(self.rows, **self.kw)
        self.assertEqual(report["powered_reset"]["final_low_min_ns"], 46000)
        self.assertFalse(report["powered_reset"]["meets_pulse_if_bounds_valid"])
        self.assertIsNone(report["conditional_dwell"])
        self.assertIsNone(report["final_joint_samples"])

    def good(self):
        # Lengthen the transition intervals to distinguish low and high
        # while keeping the rising and falling transitions slew-consistent.
        for row in self.rows:
            row[6] = 4000 if row[6] else 0
        self.rows[5][0] += 5000
        self.rows[11][0] += 5000
        self.kw.update(max_gap_ns=19000, max_slew_uv_per_us=[7, 7, 211],
                       limits_uv=[50, 60, 1478], reset_envelope_uv=[929, 1071, 929, 1071, 2000],
                       required_dwell_ns=41000)

    def test_independent_of_supply_loss(self):
        self.good()
        report = trace(self.rows, **self.kw)
        pulse = report["powered_reset"]
        self.assertTrue(pulse["meets_pulse_if_bounds_valid"])
        self.assertEqual(pulse["final_low_min_ns"], 41000)
        self.assertFalse(pulse["full_reset_proven"])
        self.assertFalse(report["continuous_off_proven"])
        self.assertFalse(report["independent_stall_exit_proven"])
        for i, col, value in ((1, 4, 940), (9, 5, 1060), (13, 4, 946), (4, 6, 3300),
                              (9, 6, 1), (11, 6, 2950)):
            rows = [r.copy() for r in self.rows]
            rows[i][col] = value
            with self.subTest(i=i, col=col):
                self.assertFalse(trace(rows, **self.kw)["powered_reset"]["meets_pulse_if_bounds_valid"])
        for opt in (dict(required_dwell_ns=41001), dict(max_slew_uv_per_us=[8, 7, 211])):
            self.assertFalse(trace(self.rows, **dict(self.kw, **opt))["powered_reset"]["meets_pulse_if_bounds_valid"])

    def test_invalid_ranges_or_mixed_claim(self):
        for opt in (dict(reset_envelope_uv=[1]*5), dict(reset_envelope_uv=[929, 1071]*2),
                    dict(reset_envelope_uv=[929, 1071]*2+[1401]), dict(recovery_limits_ns=[100]*4),
                    dict(max_slew_uv_per_us=None, required_dwell_ns=None)):
            with self.assertRaises(ValueError):
                trace(self.rows, **dict(self.kw, **opt))
