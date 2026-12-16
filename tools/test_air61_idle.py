import unittest

from air61_idle import intervals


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
