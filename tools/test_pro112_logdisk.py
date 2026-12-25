"""Replay the single-disk driver's records through the terminal witness."""
import subprocess
import unittest

import pro112_usb_dma as dma
import pro112_usb_events as events
import pro112_usb_idle as idle
import pro112_usb_owner as owner
import pro112_usb_plan as plan
import pro112_usb_span as span
import pro112_usb_stop as stop
import test_pro112_usb_idle as fixture
from test_pro112_usb_dma import DMA_SCREEN


class DirectWorkspaceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        case = fixture.UsbIdleTests
        case.setUpClass()
        lines = subprocess.check_output(["build/tests/pro112-logdisk", "--fixture"], text=True).splitlines()
        rows = [s for s in lines if s.startswith("pro112-")]
        cls.report = dict(case.report, census=dict(phases=[{}, {}, dict(end=350000)]),
                          sample=dict(session="session-0000000000000001-00"), usb_stop=dict(planned=True))

        def adapt(log):
            log = log.replace(plan.STORAGE, "\n".join([plan.DIRECT_STORAGE, plan.READY, owner.CONTROLLER]))
            log = log.replace("pages=63 retained=63", "pages=28 retained=28")
            for old, new in zip(fixture.records(), rows[3:7]+rows[13:], strict=True):
                log = log.replace(old, new)
            return log.replace(rows[3], "\n".join(rows[:4])).replace(rows[13], "\n".join(rows[7:14]))
        cls.boot = adapt(case.boot)
        cls.final = adapt(case.final)+"\n"+stop.PLAN+"\n"+dma.PLAN.replace("pages=63", "pages=28")
        cls.screen = DMA_SCREEN.replace("stable=63", "stable=28").replace("events=188", "events=160")

    def replay(self, boot, final, screen):
        report = self.report.copy()
        image = report["usb_plan"] = plan.receipts(boot, final)
        submitted = report["usb_submissions"] = span.submissions(boot, final, image)
        report["usb_events"] = events.receipts(boot, final, submitted)
        report["usb_idle"] = idle.receipts(boot, final, report)
        report["usb_owner"] = owner.receipts(boot, final, report)
        report["usb_dma"] = dma.plan(boot, final, report)
        return dma.witness(report, screen)

    def test_terminal(self):
        result = self.replay(self.boot, self.final, self.screen)
        self.assertEqual(result["usb_dma"]["stable_pages"], 28)
        self.assertFalse(result["memory_reuse_authorized"] or result["native_takeover_authorized"])

    def test_mixed_or_incomplete(self):
        for before, after in [(plan.READY, ""), (plan.READY, plan.READY+"\n"+plan.READY),
                              ("port=5 slot=1", "port=8 slot=1"), ("slot=1 ready=1", "slot=1 ready=0"),
                              (plan.DIRECT_STORAGE, plan.STORAGE), (plan.READY, plan.READY+"\n"+plan.STORAGE),
                              (plan.READY, plan.READY+"\n"+dma.HUB), (plan.READY, plan.READY+"\nusb-hotplug:"),
                              ("pages=28 retained=28", "pages=63 retained=63"), ("rings=3", "rings=14"),
                              ("commands=4", "commands=5"), ("logger=1", "logger=2"),
                              ("slot=1 hotplug", "slot=2 hotplug"), ("pages=28 release", "pages=63 release")]:
            with self.subTest(before=before, after=after):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    self.replay(self.boot, self.final.replace(before, after), self.screen)
        with self.assertRaises(ValueError):
            self.replay(self.boot, self.final, self.screen.replace("stable=28", "stable=63"))
