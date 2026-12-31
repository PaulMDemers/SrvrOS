import re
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
        trial = text.replace("fans=8", "fans=11").replace("samples=8", "samples=11").replace("transactions=27", "transactions=57")
        for i in range(1, 4):
            trial += (f"\npro112-power: n={i} fans={7+i} ac0=1 present=1 ma=-100 mv=12634 "
                      "remaining=6298 full=6483 soc=75 ac1=1 us=120000 ok=1 error=0")
        self.assertEqual(analyze(trial, values=True)["samples"][0]["current_ua"], -100000)
        lines = trial.splitlines()
        lines[-2] = lines[-2].replace("ac0=1", "ac0=0").replace("ac1=1", "ac1=0")
        lines.append("pro112-power-end: phase=3 samples=3 rejected=0 reads=8 ac=5 dc=3 partial=0 fan_half=0 state=4")
        live = "\n".join(lines)
        self.assertEqual(analyze(live, desktop=True)["desktop"]["battery_reads"], 3)
        light = (live.replace("transactions=57", "transactions=58") +
                 "\npro112-keylight: checked=1 match=1 flags=0x0000000000000050 first=1 up=3 down=1 "
                 "slider=1 peak=96 level=0 auto_off=1 errors=0")
        self.assertEqual(analyze(light, desktop=True)["fan_pairs"], 11)
        for old, new in [("checked=1", "checked=0"), ("level=0", "level=32"),
                         ("errors=0", "errors=1"), ("transactions=58", "transactions=57")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(light.replace(old, new), desktop=True)
        for old, new in [("dc=3", "dc=0"), ("phase=3", "phase=1"), ("ac1=0", "ac1=1"),
                         ("rejected=0", "rejected=1"), ("state=4", "state=2")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(live.replace(old, new), desktop=True)
        for bad in ("ac1=0", "soc=101", "us=1000001", "ok=0", "n=4", "full=5000"):
            key = bad.split("=")[0]
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                analyze(re.sub(rf"\b{key}=\d+", bad, trial, count=1), values=True)
        for old, new in [(rows[0], ""), (rows[1], rows[0]), ("0xc0", "0x40"),
                         ("73693136", "75693136"), ("size=2", "size=1"),
                         ("fans=8", "fans=7"), ("transactions=27", "transactions=28"),
                         ("stopped=1", "stopped=0"), ("failures=0", "failures=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(text.replace(old, new, 1))
