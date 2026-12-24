"""A post-halt Command observation is never permission to release memory."""
import unittest

import pro112_usb_dma as dma
import pro112_usb_stop as stop
from test_pro112_usb_stop import SCREEN

DMA_SCREEN = SCREEN.replace("USB STOP", "USB DMA") + """
pci_writes=1 checks=6 us=50130 ticks=5 fault=0
USB Command=2   stable=63   pinned=128   released=0"""


class DmaTest(unittest.TestCase):
    def setUp(self):
        self.record = dict(sample=dict(session="session-0000000000000001-00"),
                           usb_stop=dict(planned=True),
                           usb_plan=dict(pinned_pages=128, retained_pages=63, published=False),
                           usb_events=dict(snapshots=[{}, dict(events=186)]),
                           usb_idle=dict(logger_doorbells=150))
        self.log = stop.PLAN+"\n"+dma.PLAN
        self.record["usb_dma"] = dma.plan("", self.log, self.record)

    def test_independent_screen(self):
        result = dma.witness(self.record, DMA_SCREEN)
        self.assertEqual(self.record["usb_dma"]["terminal_result"], "unobserved")
        self.assertEqual(result["final_requests"], 2)
        self.assertEqual(result["usb_dma"]["stable_pages"], 63)
        self.assertFalse(result["usb_dma"]["bus_master_enabled"] or
                         result["usb_dma"]["posted_writes_drained"] or
                         result["usb_dma"]["independent_containment_proven"] or
                         result["memory_reuse_authorized"] or result["native_takeover_authorized"])
        with self.assertRaises(ValueError):
            stop.witness(self.record, DMA_SCREEN)

    def test_plan(self):
        for log in (stop.PLAN, self.log+"\n"+dma.PLAN, dma.PLAN+"\n"+stop.PLAN,
                    self.log.replace("pages=63", "pages=64"), self.log.replace("release=0", "release=1"),
                    self.log.replace("after_halt=1", "after_halt=0")):
            with self.subTest(log=log), self.assertRaises(ValueError):
                dma.plan("", log, self.record)
        with self.assertRaises(ValueError):
            dma.plan(dma.PLAN, self.log, self.record)
        for key, value in (("pinned_pages", 63), ("retained_pages", 64), ("published", True)):
            with self.subTest(field=key), self.assertRaises(ValueError):
                dma.plan("", self.log, dict(self.record, usb_plan={**self.record["usb_plan"], key: value}))

    def test_optional_hub_hid_stays_unconfigured(self):
        mouse = "pro112-usbhid: slot=5 hub_port=2 keyboard=0 mouse=1 ep0_only=1"
        keyboard = "pro112-usbhid: slot=4 hub_port=1 keyboard=1 mouse=0 ep0_only=1"
        topcase = "xhci: hid keyboard slot=7 port=12"
        full = "\n".join([dma.HUB, keyboard, mouse, topcase, "pro112-usbplan: phase=0 rid=160"])
        for log, expected in [(full, {4: "keyboard", 5: "mouse"}),
                              (full.replace(keyboard, ""), {5: "mouse"})]:
            result = dma.plan(log, log+"\n"+self.log, self.record)
            self.assertEqual(result["ep0_only"], expected)
        for old, new in [(mouse, mouse+"\n"+mouse), ("slot=5", "slot=7"), ("hub_port=2", "hub_port=1"),
                         ("keyboard=0", "keyboard=1"), ("ep0_only=1", "ep0_only=0"),
                         (dma.HUB, ""), (topcase, ""), (mouse, mouse+"\nxhci: hid mouse slot=5 port=8"),
                         (mouse, mouse+"\nxhci: slot=5 device descriptor failed")]:
            bad = full.replace(old, new)
            with self.subTest(new=new), self.assertRaises(ValueError):
                dma.deferred_inputs(bad, bad)
        with self.assertRaises(ValueError):
            dma.deferred_inputs(full, full.replace(mouse, ""))

    def test_bad_screen(self):
        for a, b in (("PASS", "REFUSED"), ("-00", "-01"), ("188", "187"),
                     ("pci_writes=1", "pci_writes=2"), ("checks=6", "checks=5"),
                     ("50130", "49999"), ("50130", "150001"), ("ticks=5 fault", "ticks=7 fault"),
                     ("fault=0", "fault=1"), ("Command=2", "Command=6"), ("stable=63", "stable=62"),
                     ("pinned=128", "pinned=63"), ("released=0", "released=1")):
            with self.subTest(change=a), self.assertRaises(ValueError):
                dma.witness(self.record, DMA_SCREEN.replace(a, b))
        for text in ("", SCREEN, DMA_SCREEN+"\n\n", DMA_SCREEN+DMA_SCREEN):
            with self.assertRaises(ValueError):
                dma.witness(self.record, text)
