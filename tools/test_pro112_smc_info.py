import unittest

from pro112_smc_info import analyze


class BatteryInfo(unittest.TestCase):
    def test_evidence(self):
        rows = [f"pro112-smc-info: key={key} size={size} type=0x{kind} flags=0xc0 match=1 fans={i}"
                for i, (key, size, kind) in enumerate([
                    ("ACIN", 1, "666c6167"), ("BBIN", 1, "666c6167"),
                    ("B0AC", 2, "73693136"), ("B0AV", 2, "75693136"),
                    ("B0RM", 2, "75693136"), ("B0FC", 2, "75693136"),
                    ("BRSC", 2, "75693136")], 1)]
        text = "\n".join(rows + [
            "pro112-smc-end: count=7 mask=127 fans=8 failures=0",
            "smc: state=3 flags=1 fans=2 samples=8 transactions=27 failures=0 error=0 phase=0",
            "smc-fans: fan0_millirpm=2100000 fan1_millirpm=2000000 flags=1 sample_us=9000000 samples=8",
            "pro112-unified: v=1 stopped=1"])
        self.assertEqual(analyze(text)["fan_pairs"], 8)
        for old, new in [(rows[0], ""), (rows[1], rows[0]), ("0xc0", "0x40"),
                         ("73693136", "75693136"), ("size=2", "size=1"),
                         ("fans=8", "fans=7"), ("transactions=27", "transactions=28"),
                         ("stopped=1", "stopped=0"), ("failures=0", "failures=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(text.replace(old, new, 1))
