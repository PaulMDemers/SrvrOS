import unittest

from air72_power import compare


class ConnectedPower(unittest.TestCase):
    def setUp(self):
        self.rows = [
            f"air72-power: phase={i} adaptive={a} samples=25 us=25000000 energy_us=25000000 "
            f"uj={80000000+i*1000000} polls={2500-1600*a} packets=5 beacons=0 ticks=2500 "
            "idle=2200 switches=6000 active_mhz=2200 core_c3plus_bp=123 pkg_c2_bp=0 pkg_c3_bp=0"
            for i, a in enumerate((0, 1, 1, 0))]
        self.rows.append("air72-power: windows=4 invalid=0")

    def test_fewer_polls_can_cost_the_same_energy(self):
        r = compare("\n".join(self.rows))
        self.assertEqual(r["baseline"]["package_mw"], 3260)
        self.assertEqual(r["adaptive"]["package_mw"], 3260)
        self.assertEqual(r["adaptive"]["polls_per_s"], 36)
        self.assertEqual(r["baseline"]["polls_per_s"], 100)

    def test_reject(self):
        log = "\n".join(self.rows)
        for bad in (log+log, "\n".join(self.rows[1:]), log.replace("invalid=0", "invalid=1"),
                    log.replace("phase=0", "phase=1"), log.replace("adaptive=1", "adaptive=0"),
                    log.replace("samples=25", "samples=24"), log.replace("idle=2200", "idle=2501"),
                    log.replace("energy_us=25000000", "energy_us=26000000")):
            with self.assertRaises(ValueError):
                compare(bad)
