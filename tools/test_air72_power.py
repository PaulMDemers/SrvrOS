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

    def test_native_parking(self):
        lines = [line.replace("adaptive=", "park_c3=").replace("polls=900", "polls=2500")
                 for line in self.rows]
        lines.append("ap-owner: v=1 admitted=1 mode=native cpus=4 bsp=0 mask=15 method=monitor-c1 "
                     "rounds=32 limit_us=20000 retained=yes")
        for i in range(1, 4):
            lines.append(f"ap-owner-cpu: id={i} seen={i} signature={0x306d4} ready_us=21 rounds=32 "
                         "max_us=7 retire_us=5 state=2 fault=0 waits=44")
        lines.append("ap-owner: completed=yes retired=yes memory=retained policy_writes=0")
        for i, a in enumerate((0, 1, 1, 0)):
            lines.append(f"air72-park: phase={i} apic=2 tsc=55000000000 c3={a*54450000000} "
                         f"attempts={a},{a},{a}")
        lines.append("air72-park: mode=native edges=8 config=1032 complete=1")
        log = "\n".join(lines)
        result = compare(log, park=True)
        self.assertEqual(result["park_c3"]["peer_c3_bp"], 9900)
        self.assertEqual(result["baseline"]["peer_c3_bp"], 0)
        with self.assertRaises(ValueError):
            compare(log)
        for old, new in (("mode=native", "mode=vm"), ("edges=8", "edges=7"),
                         ("config=1032", "config=1033"), ("1,1,1", "1,0,1"),
                         ("0,0,0", "1,0,0"), ("state=2", "state=1"), ("fault=0", "fault=1"),
                         ("max_us=7", "max_us=20001"), ("apic=2", "apic=3"),
                         ("tsc=55000000000", "tsc=33"), ("c3=5445", "c3=9999"),
                         ("park_c3=1", "adaptive=1"), ("complete=1", "complete=0")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                compare(log.replace(old, new, 1), park=True)

    def test_reject(self):
        log = "\n".join(self.rows)
        for bad in (log+log, "\n".join(self.rows[1:]), log.replace("invalid=0", "invalid=1"),
                    log.replace("phase=0", "phase=1"), log.replace("adaptive=1", "adaptive=0"),
                    log.replace("samples=25", "samples=24"), log.replace("idle=2200", "idle=2501"),
                    log.replace("energy_us=25000000", "energy_us=26000000")):
            with self.assertRaises(ValueError):
                compare(bad)
