import unittest

from haswell_vtd_capability_audit import OFFSETS, decode_sample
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
    baseline[PORT]["msi_enabled"] = False
    baseline[CARD].update(command="0x6", bus_master=True, msi_enabled=False, irq_pin=1, irq_line=0)
    values = (0x41000000, 0x10, 0xd20080, 0x20660462, 0xd20080, 0, 0xf010da, 0,
              0, 0x12345000, 0, 0x41000000)
    passes = [[list(row) for row in zip(OFFSETS, values)] for _ in range(2)]
    sample = dict(session=session, raw_samples=passes, include_all=decode_sample(passes[0]))
    return dict(sample=sample, baseline=baseline, unit="0xfed91000",
                dma_isolation="translation_disabled_at_samples",
                fence=dict(command_before="0x0006", writes=1, held_until_exit_check=True, command_after="0x0402", attach=False,
                           engine_idle_proven=False, checked_us=[1, 2, 20003, 30000], polls=1))


class ResetAudit(unittest.TestCase):
    def test_gap_to_exit(self):
        first, second = record("first"), record("second")
        second["fence"]["checked_us"] = [301658, 301745, 321852, 2530397]
        report = summarize([second, first])
        self.assertEqual(report["hold_us"], [20001, 20107])
        self.assertEqual(report["hold_to_exit_gap_us"], [9997, 2208545])
        self.assertFalse(report["continuous_fence_proven"])
        for times in (None, [], [1, 2, 20002], [1, 2, 20001, 30000], [1, 2, 20002, 20002],
                      [1, 2, 20002, 20001], [1, 2, 20002, 1 << 64], [1, 2, 20002, 30000.0]):
            first["fence"]["checked_us"] = times
            with self.subTest(times=times), self.assertRaisesRegex(ValueError, "invalid time order"):
                summarize([first])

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

    def test_isolation_samples(self):
        warm, cold = record("warm"), record("cold")
        cold["baseline"][PORT]["device_status"] = "0x10"
        for rows in warm["sample"]["raw_samples"]:
            rows[:] = list(map(tuple, rows))
        result = summarize([warm, cold])
        self.assertEqual(result["rp03_device_status"], {"0x10": 1, "0x11": 1})
        self.assertEqual(result["gsts_brackets"], 4)
        for k in ("exclusive_ownership", "interrupt_isolation", "dma_isolation", "independent_stall_exit"):
            self.assertFalse(result[k + "_proven"])
        for target in (CARD, PORT):
            for enabled in (True, None):
                r = record("one")
                r["baseline"][target]["msi_enabled"] = enabled
                with self.assertRaises(ValueError):
                    summarize([r])
        for key, value in (("irq_pin", 0), ("irq_line", 1), ("command", "0x2"), ("bus_master", False)):
            r = record("one")
            r["baseline"][CARD][key] = value
            with self.assertRaises(ValueError):
                summarize([r])
        for i in (0, 1):
            for j in (0, -1):
                for bit in range(32):
                    r = record("one")
                    r["sample"]["raw_samples"][i][j][1] ^= 1 << bit
                    with self.assertRaises(ValueError):
                        summarize([r])
        for key in ("translation_enabled", "interrupt_remapping_enabled", "queued_invalidation_enabled"):
            for value in (True, 0, None):
                r = record("one")
                r["sample"]["include_all"]["sampled_status"][key] = value
                with self.assertRaises(ValueError):
                    summarize([r])

    def test_inherited_profile(self):
        second = record("second")
        sample = second["sample"]
        for rows in sample["raw_samples"]:
            rows[9][1] += 4096
        sample["include_all"] = decode_sample(rows)
        result = summarize([record("first"), second])["inherited"]
        self.assertEqual(result["distinct_root_register_values"], 2)
        self.assertEqual(result["maximum_guest_address_bits"], 39)
        self.assertEqual(result["adjusted_guest_widths"], [48])
        self.assertIn("IQT", result["unsampled_registers"])
        for key in ("page_walk_coherent", "cold_install_eligible", "cooperative_handoff_proven",
                    "prior_work_retired"):
            self.assertFalse(result[key])

    def test_changed_inherited_sample(self):
        for i in (0, 1):
            for j in range(12):
                for field in (0, 1):
                    r = record("one")
                    r["sample"]["raw_samples"][i][j][field] ^= 4096
                    with self.subTest(i=i, j=j, field=field), self.assertRaises(ValueError):
                        summarize([r])
        for status in (0, 0xc7000000, 0x40000000):
            r = record("one")
            for rows in r["sample"]["raw_samples"]:
                rows[0][1] = rows[-1][1] = status
            r["sample"]["include_all"] = decode_sample(rows)
            with self.subTest(status=status), self.assertRaises(ValueError):
                summarize([r])
        for index, value in ((9, 0), (9, 0x12345001), (6, 0xf010db), (3, 0x20660262)):
            r = record("one")
            for rows in r["sample"]["raw_samples"]:
                rows[index][1] = value
            r["sample"]["include_all"] = decode_sample(rows)
            with self.subTest(index=index, value=value), self.assertRaises(ValueError):
                summarize([r])
