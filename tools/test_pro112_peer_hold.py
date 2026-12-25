"""Exercise the combined receipt with RAM guard and one-shot fence fixtures."""
import re
import subprocess
import unittest

import pro112_peer_hold as hold


class PeerHoldTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        census = subprocess.check_output(["build/tests/pro112-peerhold", "--fixture"], text=True).splitlines()
        assert len(census) == 97
        checkpoint = census.pop(72)
        assert checkpoint == hold.USB_READY
        fence = subprocess.check_output(["build/tests/pro112-fence", "normal"], text=True).splitlines()
        for i, t in zip((0, 1, 2, 4), (302000, 302001, 322001, 2815000)):
            fence[i] = re.sub(r"us=\d+", f"us={t}", fence[i])
        route = [f"pro112-route: phase={i} gsi=18 masked=1 msi=0 rp_msi=0 denied=0" for i in range(4)]
        prefix = ["irq: pic masked", "acpi: ioapic id=2 addr=0x00000000fec00000 gsi_base=0",
                  "ioapic: id=2 max_redir=23 phys=0x00000000fec00000 gsi_base=0",
                  "ioapic: irq=4 gsi=4 vector=36 flags=0x0000000000000000", "pci: devices=23 config=ecam",
                  "pro112-wlan: baseline=complete attach=0 BAR_access=0", *census[:24],
                  hold.DONE, hold.SAMPLED, *census[24:48], fence[0], route[0], route[1],
                  fence[1], route[2], fence[2], fence[3], *census[48:72], "xhci: firmware handoff=OS-owned",
                  checkpoint, hold.BLOCKED, "irq: enabling interrupts",
                  "workspace-log: snapshot=boot.log monotonic_us=2500000 total_before=30000 tail_limit=262144"]
        cls.boot = "\n".join(prefix)
        cls.final = "\n".join([*prefix, "workspace-log: durable snapshot=boot.log monotonic_us=2500000",
                               "hsw-sample-ref: v=1", route[3], *fence[4:], *census[72:],
                               "pro112-wlan: saving baseline and returning to Ubuntu",
                               "workspace-log: snapshot=exit.log monotonic_us=2900000 total_before=150000"])

    def check(self, boot, final):
        passes = [dict(begin=b, end=b+70000, slot_begin=b+64000, slot_end=b+66000, target_reads=12,
                       claim_released=True, retirement_verified=True) for b in (150000, 221000)]
        report = dict(dma_isolation="translation_disabled_at_samples", boundaries={}, sample=dict(passes=passes))
        hold.check(boot, final, report)
        return report["census"]

    def test_software_holds_only(self):
        result = self.check(self.boot, self.final)
        self.assertEqual([len(p["masters"]) for p in result["phases"]], [16, 16, 15, 15])
        self.assertEqual(len(result["unavailable_pending"]), 5)
        self.assertTrue(result["post_usb_checked"] and result["legacy_graphics_blocked"])
        self.assertFalse(any(result[k] for k in ("continuous_isolation_proven", "writes_authorized",
                                                 "firmware_release_proven", "prior_work_drained")))

    def test_bad_receipts(self):
        for before, after in [
            (hold.USB_READY, ""), (hold.BLOCKED, hold.BLOCKED.replace("policy=3 client=0", "policy=1 client=1")),
            (hold.USB_READY, "pro112-peer-failure: reason=pci source=16\n" + hold.USB_READY),
            (hold.BLOCKED, "intel-gfx: intel-display bus=0 dev=2 fn=0\n" + hold.BLOCKED),
            (hold.USB_READY + "\n" + hold.BLOCKED, hold.BLOCKED + "\n" + hold.USB_READY),
            ("claims=22", "claims=21"), ("inputs=24", "inputs=23"), ("serial=36", "serial=41"),
            ("usb_skipped=1", "usb_skipped=0"), ("command=1026", "command=6"), ("command=7", "command=3"),
            ("pending=1,1", "pending=1,2"), ("msix=1", "msix=2"), ("msi=1 msix=", "msi=2 msix="),
            ("begin=301501", "begin=290000"), ("begin=330001", "begin=322000"),
            ("rid=512 ", "rid=256 "), ("rid=0 ", "rid=8 "), ("line=255", "line=0"),
            ("pro112-peerhold:", "other:"), ("pro112-census:", "pro112-selector:")]:
            with self.subTest(before=before):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    self.check(self.boot.replace(before, after), self.final.replace(before, after))
        with self.assertRaises(ValueError):
            self.check(self.boot, self.final.replace("phase=2 claims=22", "phase=0 claims=22"))
