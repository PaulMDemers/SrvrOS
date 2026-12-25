"""Bind the real USB image fixture to both snapshots and the peer guard."""
import subprocess
import unittest

import pro112_usb_plan as plan
import test_pro112_peer_hold as hold


class UsbPlanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        hold.PeerHoldTests.setUpClass()
        cls.first, cls.last = subprocess.check_output(["build/tests/pro112-usbplan", "--fixture"],
                                                       text=True).splitlines()
        def insert(log):
            return log.replace(plan.USB_READY, "\n".join(["xhci: scratchpads allocated=16 array=0x1000",
                                                         plan.STORAGE, plan.USB_READY, cls.first]))
        cls.boot = insert(hold.PeerHoldTests.boot)
        cls.final = insert(hold.PeerHoldTests.final).replace("pro112-route: phase=3",
                                                             cls.last + "\npro112-route: phase=3")

    def test_unpublished(self):
        hold.PeerHoldTests().check(self.boot, self.final)
        result = plan.receipts(self.boot, self.final)
        self.assertNotIn("direct_workspace", result)
        self.assertEqual(result["retained_pages"], 66)
        self.assertEqual(result["image_pages"], 9)
        self.assertFalse(result["published"] or result["dma_granted"] or result["hardware_isolation_proven"])

    def test_refuse(self):
        for before, after in [
                (self.first, ""), (self.last, ""), (self.last, self.last+"\n"+self.last),
                (self.first, self.first+"\npro112-usbplan: refused"), (plan.STORAGE, ""),
                ("allocated=16", "allocated=15"), ("rid=160", "rid=512"), ("pinned=128", "pinned=64"),
                ("retained=66", "retained=67"), ("=66", "=129"), ("=66", "=27"),
                ("tables=9", "tables=12"), ("levels=4", "levels=3"), ("published=0", "published=1"),
                ("irq=0", "irq=1"), ("grant=0", "grant=1"), ("durable snapshot", "failed snapshot"),
                (plan.USB_READY+"\n"+self.first, self.first+"\n"+plan.USB_READY),
                ("hsw-sample-ref: v=1\n"+self.last, self.last+"\nhsw-sample-ref: v=1")]:
            with self.subTest(before=before):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    plan.receipts(self.boot.replace(before, after), self.final.replace(before, after))
        with self.assertRaises(ValueError):
            plan.receipts(self.boot, self.final.replace("=66", "=67"))
