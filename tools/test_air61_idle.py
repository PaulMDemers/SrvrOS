import unittest

from air61_idle import intervals, adaptive_comparison


class IdleReportTests(unittest.TestCase):
    def point(self, n, flags=3, energy=0, shift=14):
        return (f"air61-idle: us={n*10000000} ticks={n*1000} idle={n*800} switches={n*2300} "
                f"energy_us={n*10000000} energy={energy} shift={shift} battery_us={n*10000000-1} "
                f"flags={flags} soc=68 ua=-550000 fan_millirpm=1200000 package_mc=53000\n")

    def test_wrap(self):
        report, = intervals(self.point(1, energy=2**32-163840) + self.point(2, energy=163840))
        self.assertEqual(report["package_w"], 2)
        self.assertEqual(report["source"], "battery")
        self.assertEqual(report["idle_pct"], 80)
        self.assertEqual(report["switches_per_s"], 230)

    def test_source_and_unavailable_energy(self):
        rows = list(intervals(self.point(1, 11) + self.point(2, 11, shift=0) +
                              self.point(3, 3, energy=100) + self.point(10, 5, energy=200)))
        self.assertEqual([r["source"] for r in rows], ["AC", "transition", "unknown"])
        self.assertTrue(all(r["package_w"] is None for r in rows))

    def test_reversal(self):
        with self.assertRaises(ValueError):
            list(intervals(self.point(2) + self.point(1)))

    def test_separate_residency_scopes(self):
        from air61_idle import residency
        a = dict(valid=1023, t0=100, t1=101, c3=0, c6=0, c7=0, pc2=0,
                 pc3=0, pc6=0, pc7=0, pc8=0, pc9=0, pc10=0)
        b = dict(a, t0=199, t1=200, c7=80, pc2=70)
        self.assertEqual(residency(a, b)["c7"], 80)
        self.assertEqual(residency(a, b)["pc3"], 0)
        self.assertIsNone(residency(a, dict(b, valid=0)))
        self.assertIsNone(residency(a, dict(b, c6=21)))
        self.assertIsNone(residency(dict(a, pc3=2), b))
        self.assertIsNone(residency(a, dict(b, t0=101)))

    def test_rc6_brackets(self):
        from air61_idle import rc6_delta
        row = "air61-rc6: samples=2 start=4294967294 end=1 client_us=120000000\n"
        self.assertEqual(rc6_delta(row), 3)
        normal = "hsw-home-adaptive: held_frames=5 last_drop_us=999999999 last_latch=500\n" + row
        self.assertEqual(rc6_delta(normal.replace("120000000", "1200000000")), 3)
        self.assertIsNone(rc6_delta(normal.replace("120000000", "6000000000")))
        self.assertEqual(rc6_delta(row.replace("4294967294", "1")), 0)
        for invalid in (row + row, row.replace("samples=2", "samples=1"),
                        row.replace("4294967294", "4294967295"), row.replace("120000000", "700000000")):
            self.assertIsNone(rc6_delta(invalid))

    def test_pack_sample_and_active_time(self):
        a = self.point(1).rstrip() + " uv=8000000 mhz=2000 mperf=100\n"
        b = self.point(2).rstrip() + " uv=8000000 mhz=2000 mperf=400000100\n"
        result, = intervals(a + b)
        self.assertEqual(result["battery_sample_w"], 4.4)
        self.assertEqual(result["active_pct"], 2)
        result, = intervals(a + b.replace("flags=3", "flags=11").replace("400000100", "1"))
        self.assertIsNone(result["battery_sample_w"])
        self.assertIsNone(result["active_pct"])

    def test_adaptive_windows(self):
        text = "hsw-adaptive: begin_us=0 control_us=210000000 end_us=540000000 held_frames=96\n"
        for n in range(1, 46):
            text += f"air61-gap: us={n*10000000} released_us={max(0,n-24)*10000000}\n"
            text += self.point(n,energy=n*655360).rstrip()+" uv=8000000\n"
        report = adaptive_comparison(text)
        self.assertEqual(report["comparison"]["adaptive"]["battery_sample_w"], 4.4)
        self.assertEqual(report["comparison"]["held"]["package_w"], 4)
        self.assertEqual([len(x) for x in report["windows"].values()], [14,17])
        self.assertIsNone(adaptive_comparison(text.replace("flags=3", "flags=11"))["comparison"])
        self.assertIsNone(adaptive_comparison(text.replace("ua=-550000", "ua=0"))["comparison"])
        import re
        self.assertIsNone(adaptive_comparison(re.sub(r"released_us=\d+", "released_us=0", text))["comparison"])
        for bad in (text.replace("air61-gap:", "missing:", 1), text.replace("released_us=0", "released_us=1", 1)):
            with self.assertRaises(ValueError):
                adaptive_comparison(bad)
