"""Reconcile the logger-only C fixture with event, interrupt and fence receipts."""
import subprocess
import unittest
from copy import deepcopy

import pro112_fence as fence
import pro112_irq_quiet as quiet
import pro112_route_hold as route
import pro112_usb_events as events
import pro112_usb_idle as idle
import pro112_usb_plan as plan
import pro112_usb_span as span
import test_pro112_irq_quiet as fixture


def records():
    return subprocess.check_output(["build/tests/pro112-usbidle", "--fixture"], text=True).splitlines()


def insert(log, rows):
    result = []
    for line in log.splitlines():
        if line.startswith("pro112-irqquiet: phase=3 "):
            if idle.WORKSPACE not in log:
                result.append(idle.WORKSPACE)
            result.append(rows[3])
        if line.startswith(events.PREFIX):
            continue
        if line.startswith(span.PREFIX):
            offset = 4 if "phase=1" in line else 0
            result.extend(rows[offset:offset+3])
        else:
            result.append(line)
    return "\n".join(result)


class UsbIdleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = fixture.IrqQuietTests
        source.setUpClass()
        rows = records()
        cls.first, cls.last = rows[0], rows[4]
        cls.boot = insert(source.boot, rows)
        cls.final = insert(source.final.replace("ticks=2 int80=1", "ticks=7 int80=1"), rows)
        submitted = span.submissions(cls.boot, cls.final, plan.receipts(cls.boot, cls.final))
        cls.report = dict(usb_events=events.receipts(cls.boot, cls.final, submitted), usb_submissions=submitted,
                          interrupts=quiet.receipts(cls.boot, cls.final), fence=fence.states(cls.boot, cls.final),
                          route=route.receipts(cls.boot, cls.final, irqquiet=True))

    def test_window(self):
        result = idle.receipts(self.boot, self.final, self.report)
        self.assertTrue(result["hotplug_blocked"])
        self.assertEqual((result["elapsed_us"], result["logger_doorbells"]), (50000, 150))
        self.assertFalse(any(result[k] for k in ("controller_stopped", "hardware_drain_proven", "tables_published",
                                                 "memory_reuse_authorized", "takeover_authorized")))

    def test_late_startup(self):
        marker = idle.LOGGER
        for change in ["", "usb-hotplug: enabled=1", marker+"\nusb-hotplug: enabled=1",
                       marker+"\n"+marker, marker.replace("hotplug=0", "hotplug=1")]:
            for boot, final in [(self.boot.replace(marker, change), self.final),
                                (self.boot, self.final.replace(marker, change))]:
                with self.subTest(change=change), self.assertRaises(ValueError):
                    idle.receipts(boot, final, self.report)
        misplaced = self.final.replace(idle.WORKSPACE+"\n"+marker, marker+"\n"+idle.WORKSPACE)
        with self.assertRaises(ValueError):
            idle.receipts(self.boot, misplaced, self.report)

    def test_mutations(self):
        for before, after in [
                (self.first, ""), (self.last, self.last+"\n"+self.last), (self.last, self.first),
                (self.first, "pro112-usbidle: refused"), (self.last, self.last+"\ngap"),
                ("pending=0", "pending=1"), ("worker=0", "worker=1"), ("logger=2", "logger=8"),
                ("bells=150", "bells=149"), ("samples=6", "samples=5"), ("in=75", "in=76"),
                ("begin=2705000", "begin=2700000"), ("end=2755000", "end=2754999"),
                ("end=2755000", "end=2815001"), ("ticks=5", "ticks=7"),
                ("revoked_model=1", "revoked_model=0"), ("published=0", "published=1"),
                ("released=0", "released=1"), ("durable snapshot=window", "snapshot=window")]:
            with self.subTest(before=before):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    idle.receipts(self.boot.replace(before, after), self.final.replace(before, after), self.report)
        for path in [("outstanding_requests", 1), ("delta", "events"), ("delta", "bulk"), ("delta", "out")]:
            report = deepcopy(self.report)
            report["usb_events"][path[0]][path[1]] += 1
            with self.assertRaises(ValueError):
                idle.receipts(self.boot, self.final, report)
