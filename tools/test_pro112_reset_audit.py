import unittest

from pro112_reset_audit import CARD, PORT, inventory, summarize


PCI = """00:1c.2 PCI bridge [8086:8c14] (rev d5)
 Bus: primary=00, secondary=02, subordinate=02, sec-latency=0
 DevSta: TransPend-
 SltCap: PwrCtrl- HotPlug-

02:00.0 Network controller [14e4:43a0] (rev 03)
 Subsystem: Apple [106b:0134]
 Capabilities: [48] Power Management version 3
 Status: D0 NoSoftRst+
 Capabilities: [58] MSI
 Capabilities: [68] Vendor
 Capabilities: [ac] Express (v2) Endpoint
 DevCap: RBE+ FLReset-
 DevCtl: FLReset-
 DevSta: TransPend-
"""


def snapshot():
    return {"pci": {PORT: {"device_status": "0x11"}, CARD: {
        "device_status": "0x12", "pmcsr": "0x4008",
        "caps": {"0x48": "0x1", "0x58": "0x5", "0x68": "0x9", "0xac": "0x10"}}}}


def record(session):
    baseline = snapshot()["pci"]
    baseline[CARD].update(pmcsr="0x4108", aer_uncorrectable="0x8000", aer_correctable="0x2000")
    return dict(sample=dict(session=session), baseline=baseline,
                dma_isolation="translation_disabled_at_samples",
                fence=dict(held_until_exit_check=True, command_after="0x0402", attach=False,
                           engine_idle_proven=False, checked_us=[1, 2, 20003, 30000], polls=1))


class ResetAudit(unittest.TestCase):
    def test_inventory(self):
        self.assertFalse(inventory(PCI, snapshot())["pcie_flr"])
        for old, new in (("FLReset-", "FLReset+"), ("FLReset-", ""),
                         ("NoSoftRst+", "NoSoftRst-"), ("PwrCtrl-", "PwrCtrl+"),
                         ("subordinate=02", "subordinate=03"), ("106b:0134", "106b:0112"),
                         ("[68]", "[70]"), ("TransPend-", "TransPend+")):
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                inventory(PCI.replace(old, new, 1), snapshot())
        with self.assertRaises(ValueError):
            inventory(PCI+"\n02:00.1 sibling", snapshot())
        for key, value in (("pmcsr", "0x4000"), ("caps", {}), ("device_status", "0x32")):
            data = snapshot()
            data["pci"][CARD][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                inventory(PCI, data)

    def test_passive_evidence(self):
        result = summarize(record(str(i)) for i in range(100))
        for key in ("drain_proven", "air_status_gate_passes", "full_reset_proven", "same_boot_recovery_qualified"):
            self.assertFalse(result[key])
        for invalid in ([], [record("one"), record("one")]):
            with self.assertRaises(ValueError):
                summarize(invalid)
        for field, value in (("attach", True), ("held_until_exit_check", False),
                             ("command_after", "0x0406"), ("engine_idle_proven", True)):
            data = record("one")
            data["fence"][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                summarize([data])
        data = record("one")
        data["baseline"][CARD]["device_status"] = "0x10"
        with self.assertRaises(ValueError):
            summarize([data])
        for key in (PORT, CARD):
            data = record("one")
            data["baseline"][key]["device_status"] = "0x32"
            with self.assertRaises(ValueError):
                summarize([data])
