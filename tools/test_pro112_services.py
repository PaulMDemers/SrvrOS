import unittest

from pro112_services import describe, journal, link, policy


def sdt(sig):
    data = bytearray(36)
    data[:4] = sig
    data[4] = len(data)
    data[9] = -sum(data) & 255
    return data


ROWS = [("FACS", 64, ""), ("DSDT", 36, "Test"), ("FACP", 244, "Apple00")]
LOG = """ACPI: RSDP 0x1000 000024 (v02 APPLE )
ACPI: XSDT 0x2000 00002C (v01 APPLE Apple00 00000000)
ACPI: FACS 0x3000 000040
ACPI: FACS 0x3000 000040
ACPI: DSDT 0x4000 000024 (v01 APPLE Test 00000000)
ACPI: FACP 0x5000 0000F4 (v01 APPLE Apple00 00000000)
ACPI: Dynamic OEM Table Load:
ACPI: SSDT 0x6000 0004F0 (v01 PmRef Cpu0Cst 00000001)
ACPI: Dynamic OEM Table Load:
ACPI: SSDT 0x7000 00067C (v01 PmRef ApIst 00000001)
ACPI: Dynamic OEM Table Load:
ACPI: SSDT 0x8000 000119 (v01 PmRef ApCst 00000001)
acpi PNP0A08:00: _OSC: OS assumes control of [AER PCIeCapability]
"""


class Services(unittest.TestCase):
    def test_table_boundaries(self):
        data = sdt(b"MCFG")
        self.assertEqual(describe(data), ("MCFG", 36, ""))
        for bad in (data[:-1], data+b"x", b"", data[:-1]+b"x",
                    *(sdt(sig) for sig in (b"HEST", b"ERST", b"BERT", b"EINJ"))):
            with self.assertRaises(ValueError):
                describe(bad)

    def test_ambiguous_inventory(self):
        for bad in ("", LOG.replace("00002C", "000034"), LOG.replace("0000F4", "000024"),
                    LOG.replace("0x4000", "0x5000"), LOG.replace("RSDP", "RSDT"),
                    LOG.replace("ApCst", "Other"), LOG.replace("Dynamic OEM Table Load:", ""),
                    LOG.replace("OS assumes control", "OS requested"),
                    *(LOG + flag for flag in ("HEST", "GHES", "APEI", "Firmware First", "firmware-first"))):
            with self.assertRaises(ValueError):
                journal(bad, ROWS)

    def test_controls_are_not_services(self):
        fw = journal(LOG, ROWS)
        self.assertEqual(fw["firmware_first"], "unresolved")
        endpoint = link(dict(device="0x123c10", link="0x10110143", header="0x13c10001"),
                        dict(msi_enabled=False))
        self.assertEqual(endpoint, dict(aspm_bits=3, clkreq_enabled=True, reporting_bits=0,
                                        msi_enabled=False, aer_at_100=True))
        for active in (True, False):
            pci = {"00:1c.2": dict(aer_at_100=active),
                   "02:00.0": dict(endpoint, msi_enabled=active, reporting_bits=15 if active else 0)}
            decision = policy({"sample": dict(firmware=fw, pci=pci)})
            self.assertIsNone(decision["support_mask_to_advertise"])
            self.assertEqual(decision["missing_service_evidence"], ["aspm", "clock_pm", "msi"])
            self.assertIn("firmware-first handling unresolved", decision["blockers"])
            for key in ("apple_override", "firmware_first_excluded", "native_clear_qualified",
                        "attach", "dma_grant"):
                self.assertFalse(decision[key])
