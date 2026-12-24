"""Replay the driver fixture and refuse missing or misordered observations."""
import subprocess
import unittest

import pro112_usb_plan as plan
import pro112_usb_span as span
import test_pro112_usb_plan as fixture


class UsbSpanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = fixture.UsbPlanTests
        source.setUpClass()
        cls.first, cls.last = subprocess.check_output(["build/tests/pro112-usbspan", "--fixture"],
                                                       text=True).splitlines()

        def insert(log):
            log = log.replace("array=0x1000", "array=0x0000000040000000")
            log = log.replace("=66", "=63").replace("tables=9", "tables=11")
            return log.replace("pro112-usbplan: phase=0", cls.first+"\npro112-usbplan: phase=0").replace(
                "pro112-usbplan: phase=1", cls.last+"\npro112-usbplan: phase=1").replace(
                "hsw-sample-ref:", "workspace-log: durable snapshot=ecam.log monotonic_us=2600000\n"
                "workspace-log: durable snapshot=window.log monotonic_us=2700000\nhsw-sample-ref:")
        cls.boot, cls.final = insert(source.boot), insert(source.final)

    def check(self, boot, final):
        return span.submissions(boot, final, plan.receipts(boot, final))

    def test_coverage(self):
        result = self.check(self.boot, self.final)
        self.assertEqual(result["delta"], dict(commands=0, transfers=150, logger_in=75, logger_out=75, wraps=2))
        self.assertFalse(result["hardware_fetches_proven"] or result["takeover_authorized"])

    def test_refused_before_submission_check(self):
        first = "pro112-usbplan: refused phase=0 pages=65 visited=65 tables=9"
        last = first+"\npro112-usbplan: refused phase=1 pages=65 visited=0 tables=9"
        with self.assertRaisesRegex(ValueError, "65 retained pages, expected 63"):
            span.check_initial_extent(first, last)
        with self.assertRaisesRegex(ValueError, "changed initial"):
            span.check_initial_extent(first, last.replace("visited=65", "visited=64"))
        incomplete = first.replace("visited=65", "visited=64")
        with self.assertRaisesRegex(ValueError, "initial USB plan refused"):
            span.check_initial_extent(incomplete, incomplete)
        span.check_initial_extent(self.boot, self.final)

    def test_rejections(self):
        for before, after in [
                (self.last, ""), (self.first, ""), (self.first, self.first+"\n"+self.first),
                (self.last, "pro112-usbspan: refused"), ("slots=8", "slots=7"), ("rings=14", "rings=15"),
                ("covered=63", "covered=64"), ("tables=11", "tables=9"), ("=63", "=62"),
                ("commands=21", "commands=20"), ("in=76", "in=1"), ("out=76", "out=1"),
                ("transfers=170", "transfers=169"), ("wraps=2", "wraps=0"), ("wraps=2", "wraps=3"),
                ("40000000", "01000000"), ("40000000", "7af7a000"), ("40000000", "40000001"),
                ("durable snapshot=window", "snapshot=window"),
                ("hsw-sample-ref: v=1\n"+self.last, self.last+"\nhsw-sample-ref: v=1"),
                (self.last, self.last.replace("commands=21", "commands=22"))]:
            with self.subTest(before=before):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    self.check(self.boot.replace(before, after), self.final.replace(before, after))
        with self.assertRaises(ValueError):
            self.check(self.boot, self.final.replace(self.first, self.first.replace("in=1", "in=2")))
