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


STATUS = ("xhci: storage slot=1 stage=storage-ready disk=usb0 out=4 in=3 packet=512/512 burst=0/0 "
          "commands=37 errors=0 offline=0 wait_calls=0 wait_us=0")
TRIPLE = "/".join(["0x0000000000000000"]*3)
DEVICE = ("xhci: device slot=1 port=5 parent=0 hub_port=0 route=0x0000000000000000 slot_type=0 "
          f"addressed=1 configured=1 class={TRIPLE} iface={TRIPLE} vendor=0x00000000000013fe "
          "product=0x0000000000006700 keyboard=0 mouse=0 absolute=0 dci=0 control=5 intr=0 reports=0 mouse_reports=0")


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
            log = log.replace(plan.BLOCKED, "\n".join([STATUS, DEVICE, plan.BLOCKED]))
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

    def test_storage_dump_is_one_device(self):
        for old, new in [(STATUS, ""), (STATUS, STATUS+"\n"+STATUS), (DEVICE, ""),
                         (DEVICE, DEVICE+"\n"+DEVICE), ("slot=1 stage=", "slot=2 stage="),
                         ("disk=usb0", "disk=usb1"), ("out=4 in=3", "out=2 in=3"),
                         ("errors=0 offline=0", "errors=1 offline=0"), ("offline=0", "offline=1"),
                         ("port=5 parent=0", "port=8 parent=3"), ("6700 keyboard=0", "9999 keyboard=0")]:
            with self.subTest(change=new), self.assertRaises(ValueError):
                plan.receipts(self.boot.replace(old, new), self.final.replace(old, new))
        with self.assertRaisesRegex(ValueError, "dump changed"):
            plan.receipts(self.boot, self.final.replace("commands=37", "commands=38"))
        with self.assertRaisesRegex(ValueError, "misplaced"):
            log = self.final.replace(STATUS+"\n"+DEVICE+"\n", "").replace(
                plan.READY, "\n".join([plan.READY, STATUS, DEVICE]))
            plan.receipts(self.boot, log)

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

    def test_two_links_one_disk(self):
        def adapt(log, fast):
            # Entry can differ from the eventual disk route. The reset sample
            # cannot read either port when USBSTS.CNR is set.
            hs, ss = (0x2a0, 0x1203) if fast else (0xe03, 0x2a0)
            rows = []
            for phase in range(5):
                a, b = (0xe63, 0x2a0) if phase < 2 else (hs, ss)
                if phase == 2:
                    a = b = 0xffffffff
                rows.append(f"pro112-link: phase={phase} us={100+phase} cmd=0x{1:016x} "
                            f"sts=0x{2048 if phase == 2 else 0:016x} p5=0x{a:016x} p17=0x{b:016x}")
            if fast:
                log = log.replace("port=5 parent=", "port=17 parent=").replace(
                    "512/512 burst=0/0", "1024/1024 burst=3/3")
            return log.replace(plan.READY, "\n".join(rows+[plan.FAST if fast else plan.READY]))

        for fast in (False, True):
            boot, final = adapt(self.boot, fast), adapt(self.final, fast)
            info = plan.receipts(boot, final)["link"]
            self.assertEqual(info["port"], 17 if fast else 5)
            self.assertIsNone(info["samples"][2]["connected"])
            self.assertEqual(info["samples"][0]["connected"], [5])
            self.assertFalse(info["continuous_link_proven"])
            self.assertEqual(self.replay(boot, final, self.screen)["usb_dma"]["stable_pages"], 28)
            with self.assertRaises(ValueError):
                plan.receipts(boot, final.replace("us=102 cmd=", "us=101 cmd="))
        for old, new in (("port=17 parent=", "port=5 parent="), ("1024/1024", "512/512"),
                         ("burst=3/3", "burst=0/0"), ("phase=2 us=102", "phase=1 us=102"),
                         ("phase=3 us=103", "phase=3 us=100"), ("ffffffff", "fffffff0"),
                         ("00001203", "00001201"), ("00001203", "00000e03"), ("000002a0", "00000e03")):
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                plan.receipts(boot.replace(old, new), final.replace(old, new))
