import unittest

from pro112_power import expected, fixture, unpack


class PowerTests(unittest.TestCase):
    def test_no_archive_or_partial_scope(self):
        for records in ({}, {"DSDT": {}}, {"dynamic/SSDT10": {}}):
            with self.assertRaises(ValueError):
                unpack(records)
        with self.assertRaises(ValueError):
            fixture("Method (APPD, 0, Serialized) {}")

    def test_disabled_gate(self):
        for mask in range(256):
            if mask & 3 != 3:
                self.assertEqual(expected(mask), (0, 0, 0, (mask >> 3) & 1))

    def test_down_without_ack(self):
        for link in (0, 32):
            self.assertEqual(expected(3 | 8 | link), (1, 0, 0, 0))
            self.assertEqual(expected(3 | 8 | link | 4), (0, 0, 0, 1))

    def test_configuration_does_not_prove_cycle(self):
        for case in (0, 4, 16 | 8):
            self.assertEqual(expected(128 | 3 | case)[:3], (0, 0, 1))

    def test_retry_exhaustion(self):
        for link, absent in ((0, 0), (0, 64), (32, 64)):
            self.assertEqual(expected(128 | 3 | 16 | link | absent), (4, 5, 0, 1))
        self.assertEqual(expected(128 | 3 | 16 | 32), (0, 1, 1, 1))
