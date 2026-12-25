"""Replay the real C observer fixture inside the interrupt and USB checks."""
import subprocess
import unittest

import pro112_usb_events as events
import pro112_usb_plan as plan
import pro112_usb_span as span
import test_pro112_irq_quiet as fixture


def records():
    return subprocess.check_output(["build/tests/pro112-usbevents", "--fixture"], text=True).splitlines()


def insert(log, rows):
    result = []
    for line in log.splitlines():
        if line.startswith(span.PREFIX):
            offset = 2 if "phase=1" in line else 0
            result.extend(rows[offset:offset+2])
        else:
            result.append(line)
    return "\n".join(result)


class UsbEventTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = fixture.IrqQuietTests
        source.setUpClass()
        cls.first, cls.early, cls.last, cls.late = rows = records()
        cls.boot, cls.final = (insert(s, rows) for s in (source.boot, source.final))

    def check(self, boot, final):
        return events.receipts(boot, final, span.submissions(boot, final, plan.receipts(boot, final)))

    def test_pending(self):
        fixture.IrqQuietTests().check(self.boot, self.final)
        result = self.check(self.boot, self.final)
        self.assertEqual(result["delta"]["events"], 152)
        self.assertEqual(result["outstanding_requests"], [3, 1])
        self.assertEqual(result["logger_requests_pending"], [0, 0])
        self.assertFalse(any(result[k] for k in ("controller_stopped", "hardware_fetches_proven",
                                                 "prior_work_drained", "memory_reuse_authorized", "takeover_authorized")))

    def test_mutations(self):
        for before, after in [
                (self.first, ""), (self.last, self.last+"\n"+self.last), (self.last, self.first),
                (self.last, "pro112-usbevents: refused"), (self.last, self.last+"\ngap"),
                ("events=188", "events=187"), ("control=9", "control=8"), ("short=2", "short=9"),
                ("bulk=154", "bulk=153"), ("input=1", "input=0"), ("data=9", "data=8"),
                ("hub=1", "hub=0"), ("keyboard=1", "keyboard=2"), ("pad=0", "pad=1"),
                (self.last, self.last.replace("out=76", "out=75")),
                (self.first, self.first.replace("commands=21", "commands=22")),
                (self.last, self.last.replace("ports=1", "ports=0").replace("events=188", "events=187")),
                (self.last, self.last.replace("short=2", "short=4").replace("events=188", "events=190"))]:
            with self.subTest(before=before, after=after):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    self.check(self.boot.replace(before, after), self.final.replace(before, after))
        with self.assertRaises(ValueError):
            self.check(self.boot, self.final.replace(self.first, self.first.replace("pad=1", "pad=0")))
