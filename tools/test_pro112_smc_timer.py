"""Emulated sysfs only. No controller or writable SMC key backend."""
import unittest
from unittest.mock import patch

from pro112_smc_timer import CAUSE_KEYS, KEYS, capture, check_directory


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
                name, fmt, length = {**KEYS, **CAUSE_KEYS}[owner.index]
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

    def test_cause_brackets_and_all_selector_failures(self, _):
        rev = bytes.fromhex("010203040506")
        reads = [rev] + [b"\x07", b"\x07\x01", b"\xc2", b"\x07\x01", b"\x07",
                         b"\x00", b"\x00\x00", b"\x00"]*3 + [rev]
        for i in range(len(reads)):
            driver = Driver()
            driver.values = reads.copy()
            driver.values[i] = OSError("read lost")
            with self.subTest(i=i), self.assertRaises(OSError):
                capture(driver, cause=True)
            self.assertEqual(driver.index, 77)
            self.assertEqual(len(driver.values), len(reads)-i-1)
        driver = Driver()
        driver.values = reads.copy()
        driver.values[-1] = bytes(6)
        with self.assertRaisesRegex(ValueError, "revision changed"):
            capture(driver, cause=True)
        self.assertEqual(driver.index, 77)
        driver.values = reads.copy()
        driver.values[5] = b"\x06"
        driver.writes.clear()
        result = capture(driver, cause=True)
        self.assertEqual(result["revision"], rev.hex())
        self.assertEqual(result["samples"][0]["MSPP"], ["07", "06"])
        self.assertEqual(result["samples"][0]["MSSD"], "c2")
        self.assertEqual(driver.writes, [458]+[326, 327, 338, 327, 326, 388, 389, 388]*3+[458, 77])
        self.assertFalse(result["recovery_verified"])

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


class TimerReplay(unittest.TestCase):
    def setUp(self):
        self.rows = [dict(start_ns=i*1000000010+1, end_ns=i*1000000010+11, NATJ="00", NATi="0000")
                     for i in range(3)]
        self.record = dict(samples=self.rows, selector_restored=True, recovery_verified=False)

    def test_measurements_never_prove_recovery(self):
        from pro112_wlan_smc import timer_observations
        summary = timer_observations(self.record)
        self.assertTrue(summary["all_zero"])
        self.assertFalse(summary["recovery_verified"])
        self.assertEqual(summary["windows_ns"], [10]*3)
        self.assertEqual(summary["span_ns"], 2000000030)
        for key, raw in (("NATJ", "02"), ("NATi", "000a")):
            self.rows[1][key] = raw
            summary = timer_observations(self.record)
            self.assertFalse(summary["all_zero"] or summary["recovery_verified"])
            self.rows[1][key] = "0"*len(raw)

    def test_reject_timing_width_and_unsupported_claims(self):
        from pro112_wlan_smc import timer_observations
        for patch in (dict(selector_restored=False), dict(recovery_verified=True),
                      dict(samples=self.rows[:2]), dict(samples=self.rows[::-1])):
            with self.assertRaises(ValueError):
                timer_observations({**self.record, **patch})
        for patch in (dict(start_ns=True), dict(end_ns=-1), dict(start_ns=1000000010),
                      dict(NATJ="0000"), dict(NATi="00"), dict(NATi="xx01"), dict(NATJ=0)):
            with self.assertRaises(ValueError):
                timer_observations({**self.record, "samples": [self.rows[0], {**self.rows[1], **patch}, self.rows[2]]})


class NativeTimer(unittest.TestCase):
    row = "pro112-timer: begin=100 end=115 job_flags=129 timer_flags=192 job=0 hi=0 lo=0 writes=0"

    def check(self, row, other=None, stop=120):
        from pro112_smc_timer import native_receipt
        def log(value):
            return f"pro112-draincheck: ok=1 reads=66\n{value}\npro112-fwmap: phase=2 cpu=0"
        info = dict(drain_check=dict(end_us=99), firmware_map=dict(samples=[
            {}, dict(us=95, cpu=0, smi=17), dict(us=stop, cpu=0, smi=18)]))
        return native_receipt(log(row), log(row if other is None else other), info)

    def test_readback(self):
        result = self.check(self.row)
        self.assertTrue(result["matches_ubuntu_zero_sample"])
        self.assertEqual(result["enclosing_smi_delta_mod32"], 1)
        self.assertEqual((result["job_flags"], result["timer_flags"]), (129, 192))
        active = self.check(self.row.replace("job=0 hi=0 lo=0", "job=2 hi=1 lo=10"))
        self.assertEqual((active["NATi"], active["NATJ"]), ("010a", "02"))
        self.assertFalse(active["matches_ubuntu_zero_sample"])
        for name in ("exclusive_owner_proven", "arming_verified", "recovery_verified"):
            self.assertFalse(active[name])

    def test_invalid_samples(self):
        for a, b in (("begin=100", "begin=98"), ("115", "100"), ("115", "121"),
                     ("129", "127"), ("192", "256"), ("lo=0", "lo=256"),
                     ("writes=0", "writes=1"), ("job=0", "job=00")):
            with self.subTest(a=a, b=b), self.assertRaises(ValueError):
                self.check(self.row.replace(a, b))
        for row in ("", "pro112-timer: refused", self.row+"\n"+self.row, "x\n"+self.row):
            with self.assertRaises(ValueError):
                self.check(row)
        with self.assertRaises(ValueError):
            self.check(self.row, self.row.replace("129", "192"))
        with self.assertRaises(ValueError):
            self.check(self.row.replace("115", "500100"), stop=500101)


class CauseReplay(unittest.TestCase):
    boot = "00000000-1111-2222-3333-444444444444"

    def record(self):
        return dict(bios="MBP112.88Z.0142.B00.1708080655", revision="010203040506",
                    boot_id=self.boot, selector=0, selector_restored=True, recovery_verified=False,
                    samples=[dict(start_ns=i*2000000000+1, end_ns=i*2000000000+2, MSSD="c3",
                                  MSPP=["07", "07"], MSPS=["0701", "0701"], NATJ="00", NATi="0000")
                             for i in range(3)])

    def test_context_and_signed_code_do_not_prove_expiry(self):
        from pro112_smc_cause import analyze
        for raw, signed, hint in (("c3", -61, "shutdown"), ("c2", -62, "restart"), ("05", 5, None)):
            record = self.record()
            for row in record["samples"]:
                row["MSSD"] = raw
            report = analyze(record, self.boot)
            self.assertEqual(report["cause_signed"], [signed]*3)
            self.assertEqual(report["catalog_timer_label"], hint)
            self.assertFalse(any(report[k] for k in ("arming_verified", "expiry_verified",
                                 "cause_freshness_proven", "independent_card_reset_proven", "dma_granted")))
        for key, changed in (("MSPP", ["07", "06"]), ("MSPS", ["0000"]*2), ("MSSD", "c2")):
            record = self.record()
            record["samples"][1][key] = changed
            report = analyze(record, self.boot)
            self.assertFalse(report["stable_context"])
            self.assertIsNone(report["catalog_timer_label"])

    def test_invalid_record(self):
        from pro112_smc_cause import analyze
        for key, value in (("boot_id", "other"), ("selector_restored", False), ("revision", "0"),
                           ("bios", "other"), ("selector", 601), ("recovery_verified", True)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                analyze(dict(self.record(), **{key: value}), self.boot)
        for key, value in (("MSPP", ["07"]), ("MSPS", ["0000", "xx"]), ("MSSD", 0),
                           ("NATi", "00"), ("end_ns", -1), ("start_ns", True)):
            record = self.record()
            record["samples"][1][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                analyze(record, self.boot)
