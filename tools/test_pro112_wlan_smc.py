import unittest

from pro112_wlan_smc import SENSORS, analyze, inventory


class WirelessSensors(unittest.TestCase):
    def setUp(self):
        self.record = dict(restored=True, samples=[dict.fromkeys(SENSORS, "0000") for _ in range(12)])

    def test_zero_and_nominal_readings_are_inconclusive(self):
        result = analyze(self.record)
        self.assertEqual(result["zero_pairs"], 12)
        for row in self.record["samples"]:
            row.update(IAPC="0800", PAPC="034d", VTPC="069a")
        other = analyze(self.record)
        self.assertEqual(other["zero_pairs"], 0)
        self.assertEqual(other["ranges"]["IAPC"]["maximum"], 1)
        self.assertEqual(other["evidence"], result["evidence"])

    def test_fixed_point_ranges(self):
        for key, fmt in SENSORS.items():
            self.record["samples"][1][key] = f"{1 << int(fmt[-1], 16):04x}"
        for sensor in analyze(self.record)["ranges"].values():
            self.assertEqual(sensor, dict(minimum=0, maximum=1, distinct=2))

    def test_bad_reads(self):
        for value in (None, {"errno": 5}, "ffff", "000", "000000", "8000", "-001"):
            self.record["samples"][3]["IAPC"] = value
            with self.assertRaises(ValueError):
                analyze(self.record)

    def test_incomplete_or_extra(self):
        for change in (dict(restored=False), dict(samples=self.record["samples"][:-1])):
            with self.assertRaises(ValueError):
                analyze({**self.record, **change})
        self.record["samples"][3]["VNEW"] = "0000"
        with self.assertRaises(ValueError):
            analyze(self.record)

    def test_unreviewed_inventory(self):
        for n in (600, 601):
            with self.assertRaises(ValueError):
                inventory(dict(keys=[["VNEW", "sp69", 2]]*n, count=n, passes=2, restored=True))
