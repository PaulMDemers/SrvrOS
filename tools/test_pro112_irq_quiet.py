"""Combine the host interrupt observer with the existing USB submission fixtures."""
import subprocess
import unittest

import pro112_irq_quiet as quiet
import pro112_peer_hold as hold
import test_pro112_usb_span as fixture


def records():
    lines = subprocess.check_output(["build/tests/pro112-irqquiet", "--fixture"], text=True).splitlines()
    return [s for s in lines if s.startswith(quiet.PREFIX)]


def insert(log, rows):
    log = log.replace("ioapic: irq=4 gsi=4 vector=36 flags=0x0000000000000000",
                      "pro112-serial: receive_irq=0 route=none")
    log = log.replace("masked=23 serial=36", "masked=24 serial=0")
    for i, row in enumerate(rows):
        before = "workspace-log: snapshot=boot.log " if i == 3 else f"pro112-peerhold: phase={min(i, 3)} "
        log = log.replace(before, row+"\n"+before)
    return log


class IrqQuietTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = fixture.UsbSpanTests
        source.setUpClass()
        cls.rows = records()
        cls.boot, cls.final = (insert(s, cls.rows) for s in (source.boot, source.final))

    def check(self, boot, final):
        passes = [dict(begin=b, end=b+70000, slot_begin=b+64000, slot_end=b+66000, target_reads=12,
                       claim_released=True, retirement_verified=True) for b in (150000, 221000)]
        report = dict(dma_isolation="translation_disabled_at_samples", boundaries={}, sample=dict(passes=passes))
        hold.check(boot, final, report, irqquiet=True)
        self.assertIsNone(report["census"]["serial_vector"])
        fixture.UsbSpanTests().check(boot, final)
        return quiet.receipts(boot, final)

    def test_checkpoints(self):
        result = self.check(self.boot, self.final)
        self.assertEqual([r["ticks"] for r in result["checkpoints"]], [0, 0, 0, 1, 2])
        self.assertEqual(result["masked_inputs"], 24)
        self.assertFalse(result["takeover_authorized"] or result["source_attribution_proven"]
                         or result["continuous_irq_proven"])
        with self.assertRaises(ValueError):
            hold.receipts(self.boot, self.final)
        with self.assertRaises(ValueError):
            quiet.receipts(fixture.UsbSpanTests.boot, fixture.UsbSpanTests.final)

    def test_mutations(self):
        a, b, c, d, e = self.rows
        for before, after in [
                (a, ""), (b, b+"\n"+b), (c, b), (d, ""), (e, "pro112-irqquiet: refused"),
                ("pic=65535", "pic=65534"), ("pending32=3", "pending32=4"), ("other=0", "other=1"),
                ("passes=2", "passes=1"), ("vectors=224", "vectors=223"),
                ("receive_irq=0", "receive_irq=1"), ("masked=24 serial=0", "masked=23 serial=36"),
                (a, "serial: com1 rx irq enabled\n"+a), (a, a+"\ngap"),
                ("lint=65536", "lint=4096"), ("tmr=0,", "tmr=1,"), ("tmr=0,", "tmr=4294967296,"),
                (d, d.replace("256", "64")), (e, e.replace("1024", "0")),
                ("ticks=1", "ticks=0"), ("ticks=2", "ticks=1"), (c, c.replace("int80=0", "int80=2")),
                ("int80=1", f"int80={2**64}"), ("irq: enabling interrupts\n"+d, d+"\nirq: enabling interrupts")]:
            with self.subTest(before=before, after=after):
                self.assertIn(before, self.final)
                with self.assertRaises(ValueError):
                    self.check(self.boot.replace(before, after), self.final.replace(before, after))
        with self.assertRaises(ValueError):
            self.check(self.boot, self.final.replace("pending32=3", "pending32=0"))
