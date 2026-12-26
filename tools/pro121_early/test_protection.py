"""Independent boundary tests for the host-only PMR comparison."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from protection import HIGH, LIMIT, MIB, PAGES, RUNS, compare, envelope, ssd, storage_footprint, sweep


class ProtectionTests(unittest.TestCase):
    def test_policy(self):
        span = envelope(RUNS)
        self.assertEqual(compare(None, None, RUNS), "no peer filter")
        for left, right in [(None, span), (span, None), (span, (HIGH, HIGH + MIB))]:
            self.assertEqual(compare(left, right, RUNS), "different unit policies")
        self.assertEqual(compare(span, span, RUNS, inherited=False),
                         "would change protected memory configuration")
        self.assertEqual(compare(span, span, RUNS), "required scanout also denied")
        self.assertEqual(compare(span, span, RUNS, fetch="unknown"), "display access unresolved")
        self.assertEqual(compare(span, span, RUNS, fetch="exempt"), "geometry only")
        for bad in [(HIGH, HIGH), (HIGH+1, span[1]), (HIGH, span[1]-1),
                    (HIGH-MIB, span[1]), (HIGH, LIMIT+MIB)]:
            with self.assertRaises(ValueError):
                compare(bad, bad, RUNS)

    def test_footprint(self):
        data = sweep()
        self.assertEqual((data["inside_arenas"], data["cover_all_six"]), (1176, 3))
        self.assertEqual((data["min_mib"], data["extra_pages"]), (46, 3456))
        self.assertEqual(data["extra_arena_pages"], 3968)
        self.assertEqual(data["grants"], 0)
        # Even a tightly packed pair requires rounding. Preserve the last
        # fetch and padding pages when computing the exclusive upper bound.
        packed = [(HIGH+sum(PAGES[:i]), HIGH+sum(PAGES[:i+1])) for i in range(6)]
        self.assertEqual(envelope(packed), (HIGH, HIGH+33*MIB))
        short = HIGH, HIGH+32*MIB
        self.assertEqual(compare(short, short, packed), "incomplete direct DMA coverage")
        end = RUNS[:-1]+((LIMIT-1360, LIMIT),)
        self.assertEqual(envelope(end), (HIGH, LIMIT))
        for runs in (RUNS[:-1], RUNS[:3]*2, RUNS[:-1]+((LIMIT-1359, LIMIT+1),),
                     RUNS[:-1]+((HIGH-1360, HIGH),)):
            with self.assertRaises(ValueError):
                envelope(runs)

    def test_active_storage(self):
        rows = ["bcm43602-engine: rid=1024 command=6 power=0 pending=0",
                "bcm43602-ssd: stable=1 wide=1", "bcm43602-pin: installed=1",
                "bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0",
                "bcm43602-dma: rid=0300 bridge=00:1c.2 unit=fed91000 other_masters=23"]
        for i in range(2):
            rows.extend([f"bcm43602-dma: sample={i} gsts=0x0000000041000000 translation=0 root_present=1",
                         f"bcm43602-ahci: sample={i} enabled=1 ports=1 start=1 fis=1 "
                         "list_running=1 receive_running=1 issued_or_active=0"])
        self.assertEqual(ssd(rows)["pmr"], "unobserved")
        with self.assertRaises(ValueError):
            ssd(rows + ["bcm43602-ssd: stable=1 wide=0"])
        for i in range(len(rows)):
            for altered in (rows[:i]+rows[i+1:], rows+[rows[i]]):
                with self.assertRaises(ValueError):
                    ssd(altered)

        area = " type=5 begin=0x0000000074814000 end=0x000000008ace9000 tag=1"
        rows[2:2] = ["bcm43602-ssd: buffer=0 base=0x0000000074d03000 bytes=1024"+area,
                     "bcm43602-ssd: buffer=1 base=0x0000000074d04000 bytes=256"+area]
        self.assertFalse(storage_footprint(rows, late=False)["authority"])
        rows.extend(["bcm43602-ssd: buffer=0 late_tag=1 match=0",
                     "bcm43602-ssd: buffer=1 late_tag=1 match=0", "bcm43602-pin: held=1"])
        self.assertTrue(storage_footprint(rows, late=True)["late_pin_checked"])
        for i in range(len(rows)):
            with self.assertRaises(ValueError):
                storage_footprint(rows[:i]+rows[i+1:], late=True)
        for old, new in (("74d04000", "74d03000"), ("bytes=256", "bytes=4096"),
                         ("type=5", "type=0"), ("8ace9000", "74d04000"),
                         ("match=0", "match=1"), ("late_tag=1", "late_tag=0")):
            with self.assertRaises(ValueError):
                storage_footprint([r.replace(old, new) for r in rows], late=True)


if __name__ == "__main__":
    unittest.main()
