import unittest
from copy import deepcopy

import pro112_usb_stop as stop

SCREEN = """USB STOP PASS   session-0000000000000001-00
events=188 bells=152 writes=3 fault=0
samples=6 elapsed_us=50000 ticks=5
Halted   EINT=0   IP=0   IE=0   PCI and IRQ holds retained"""


class TerminalTest(unittest.TestCase):
    def setUp(self):
        self.log = "\n".join(["pro112-census: rid=1792", stop.PLAN,
                              "pro112-wlan: saving baseline and returning to Ubuntu"])
        self.record = dict(sample=dict(session="session-0000000000000001-00"),
                           usb_events=dict(snapshots=[{}, dict(events=186)]),
                           usb_owner=dict(samples=[dict(command=1, status=24, iman=1) for _ in range(9)]),
                           usb_idle=dict(logger_doorbells=150))

    def test_separate_evidence(self):
        self.record["usb_stop"] = stop.plan("", self.log, self.record)
        self.assertEqual(self.record["usb_stop"]["terminal_result"], "unobserved")
        result = stop.witness(self.record, SCREEN)
        self.assertEqual(result["final_requests"], 2)
        self.assertFalse(result["primary_pending"] or result["prior_work_drained"] or
                         result["native_takeover_authorized"] or result["memory_reuse_authorized"])
        self.assertEqual(self.record["usb_stop"]["terminal_result"], "unobserved")

    def test_wrong_plan(self):
        for bad in ["", stop.PLAN+"\n"+stop.PLAN, stop.PLAN.replace("planned=1", "planned=0")]:
            with self.assertRaises(ValueError):
                stop.plan("", self.log.replace(stop.PLAN, bad), self.record)
        with self.assertRaises(ValueError):
            stop.plan(stop.PLAN, self.log, self.record)
        with self.assertRaises(ValueError):
            stop.plan("", self.log.replace(stop.PLAN, "")+"\n"+stop.PLAN, self.record)
        with self.assertRaises(ValueError):
            stop.plan("", self.log.split("\n", 1)[1], self.record)
        for k in ("command", "status", "iman"):
            bad = deepcopy(self.record)
            bad["usb_owner"]["samples"][4][k] = 0
            with self.assertRaises(ValueError):
                stop.plan("", self.log, bad)

    def test_wrong_witness(self):
        self.record["usb_stop"] = stop.plan("", self.log, self.record)
        for a, b in [("PASS", "REFUSED"), ("-00", "-01"), ("188", "186"), ("152", "151"),
                     ("writes=3", "writes=4"), ("fault=0", "fault=8"), ("samples=6", "samples=5"),
                     ("50000", "49999"), ("50000", "150001"), ("ticks=5", "ticks=7"),
                     ("IP=0", "IP=1"), ("EINT=0", "EINT=1"), ("IE=0", "IE=1")]:
            with self.subTest(a=a), self.assertRaises(ValueError):
                stop.witness(self.record, SCREEN.replace(a, b))
        for bad in ("", self.log, SCREEN+SCREEN):
            with self.assertRaises(ValueError):
                stop.witness(self.record, bad)
