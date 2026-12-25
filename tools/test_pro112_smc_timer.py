"""Emulated sysfs only. No controller or writable SMC key backend."""
import unittest
from unittest.mock import patch

from pro112_smc_timer import KEYS, capture, check_directory


class Driver:
    def __init__(self):
        self.index = 77
        self.writes = []
        self.values = [bytes(1), bytes(2), bytes(1)]*3
        self.fail = None
        self.change = None

    def __truediv__(self, field):
        owner = self

        class Field:
            def read_text(self):
                if field == owner.fail:
                    raise OSError("unavailable")
                if field == "key_at_index":
                    return str(owner.index)
                if field == "key_count":
                    return "601"
                name, fmt, length = KEYS[owner.index]
                return {"key_at_index_name": name, "key_at_index_type": fmt,
                        "key_at_index_data_length": str(length)}[field]+"\n"

            def read_bytes(self):
                if field != "key_at_index_data":
                    raise AssertionError(field)
                if owner.change:
                    owner.index = owner.change
                value = owner.values.pop(0)
                if isinstance(value, Exception):
                    raise value
                return value

            def write_text(self, text):
                if field != "key_at_index":
                    raise AssertionError(field)
                owner.index = int(text)
                owner.writes.append(owner.index)

        return Field()


@patch("pro112_smc_timer.time.sleep", return_value=None)
class Timer(unittest.TestCase):
    def test_zero_and_nonzero_are_only_observations(self, _):
        for job in (0, 1, 2, 255):
            driver = Driver()
            driver.values = [bytes([job]), b"\x00\x0a", bytes([job])]*3
            result = capture(driver)
            self.assertTrue(result["selector_restored"])
            self.assertFalse(result["recovery_verified"])
            self.assertEqual(driver.writes, [388, 389, 388]*3+[77])
            self.assertEqual([s["NATi"] for s in result["samples"]], ["000a"]*3)

    def test_read_failure_restores_selector(self, _):
        for failure in (OSError(), InterruptedError(), b"", bytes(3)):
            for position in range(9):
                driver = Driver()
                driver.values[position] = failure
                with self.assertRaises((OSError, ValueError)):
                    capture(driver)
                self.assertEqual(driver.index, 77)
                self.assertEqual(len(driver.values), 8-position)

    def test_reject_change_and_do_not_clobber_another_user(self, _):
        driver = Driver()
        driver.change = 83
        with self.assertRaises(ValueError):
            capture(driver)
        self.assertEqual(driver.index, 83)
        driver = Driver()
        driver.values[2] = b"\x02"
        with self.assertRaises(ValueError):
            capture(driver)
        self.assertEqual(driver.index, 77)
        driver = Driver()
        driver.fail = "key_at_index_type"
        with self.assertRaises(OSError):
            capture(driver)
        self.assertEqual(driver.index, 77)
        self.assertEqual(len(driver.values), 9)

    def test_different_interface_rejected(self, _):
        entries = [["other"] for _ in range(601)]
        for i, descriptor in KEYS.items():
            entries[i] = list(descriptor)
        self.assertFalse(check_directory(dict(keys=entries))["recovery_verified"])
        entries[500] = ["OSWD", "ui16", 2]
        with self.assertRaises(ValueError):
            check_directory(dict(keys=entries))
