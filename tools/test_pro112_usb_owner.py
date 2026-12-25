"""Exercise register readback against the actual mock driver and idle log."""
import subprocess
import unittest
from copy import deepcopy

import pro112_usb_idle as idle
import pro112_usb_owner as owner
import test_pro112_usb_idle as fixture


class OwnerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        case = fixture.UsbIdleTests
        case.setUpClass()
        lines = subprocess.check_output(["build/tests/pro112-usbowner", "--fixture"], text=True).splitlines()
        cls.rows = [s for s in lines if s.startswith(owner.PREFIX)]
        assert [s for s in lines if s not in cls.rows] == fixture.records()

        def add(log):
            log = log.replace(owner.USB_READY, owner.CONTROLLER+"\n"+owner.USB_READY)
            return log.replace(case.first, "\n".join(cls.rows[:3]+[case.first])).replace(
                case.last, "\n".join(cls.rows[3:]+[case.last]))
        cls.boot, cls.final = add(case.boot), add(case.final)
        cls.report = dict(case.report, census=dict(phases=[{}, {}, dict(end=350000)]),
                          usb_idle=idle.receipts(cls.boot, cls.final, case.report))

    def test_ownership_observation(self):
        result = owner.receipts(self.boot, self.final, self.report)
        self.assertEqual(len(result["samples"]), 9)
        self.assertEqual(result["live_pairs"], 7)
        self.assertFalse(any(v for k, v in result.items() if k.endswith(("_proven", "_authorized", "_drained"))))

    def test_refuse(self):
        for key, change in [
                (self.rows[0], ""), (self.rows[4], self.rows[4]+"\n"+self.rows[4]),
                (self.rows[5], "pro112-usbowner: refused"), ("stage=6", "stage=7"), ("pairs=1", "pairs=0"),
                ("offset=2048", "offset=65532"), ("control=0", "control=16"), ("legacy=16777217", "legacy=1"),
                ("command=0", "command=1"), ("status=1", "status=0"), ("status=0", "status=4096"),
                ("command=1", "command=5"), ("iman=1", "iman=3"), ("size=1", "size=2"),
                ("dcbaa=1073737728", "dcbaa=1073741824"), ("erst=1073819648", "erst=1073815552"),
                ("erdp=1073816128", "erdp=1073816480"), ("erdp=1073816480", "erdp=1073816496"),
                ("writes=0", "writes=1"), ("us=500000", "us=349999"), ("us=2715000", "us=2714999"),
                ("us=2755000", "us=2755001"), (owner.CONTROLLER, owner.CONTROLLER.replace("op=yes", "op=no")),
                (self.rows[8], self.rows[8]+"\ngap")]:
            with self.subTest(key=key):
                self.assertIn(key, self.final)
                with self.assertRaises(ValueError):
                    owner.receipts(self.boot.replace(key, change), self.final.replace(key, change), self.report)
        with self.assertRaises(ValueError):
            owner.receipts(self.boot, self.final.replace("us=500000", "us=500001"), self.report)
        changed = deepcopy(self.report)
        changed["usb_events"]["snapshots"][1]["events"] += 1
        with self.assertRaises(ValueError):
            owner.receipts(self.boot, self.final, changed)
