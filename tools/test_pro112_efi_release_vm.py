"""Reject handoff traces that look good only at the final sample."""
import struct
import unittest

import pro112_efi_active as active
import pro112_efi_snp as snp
from pro112_efi_release_vm import CASES, expected_accesses, verify_trace


class TraceTest(unittest.TestCase):
    def test_closed_intervals(self):
        for name in CASES:
            rows = expected_accesses(name)
            verify_trace(name, ["earlier enumeration"] + rows)
            for i in range(len(rows)):
                with self.subTest(name=name, lost=i), self.assertRaises(RuntimeError):
                    verify_trace(name, rows[:i] + rows[i+1:])
            with self.assertRaises(RuntimeError):
                verify_trace(name, rows[:6] + rows)

    def test_regrant_or_peer_disruption(self):
        rows = expected_accesses("fenced")
        index = rows.index("pci_cfg_write e1000 00:05.0 @0x4 <- 0x403") + 1
        for dev, wrong, restored in (("e1000 00:05.0", 7, 0x403), ("e1000 00:06.0", 3, 7),
                                     ("ich9-ahci 00:1f.2", 0, 7)):
            transient = [f"pci_cfg_write {dev} @0x4 <- {value:#x}" for value in (wrong, restored)]
            with self.subTest(dev=dev), self.assertRaises(RuntimeError):
                verify_trace("fenced", rows[:index] + transient + rows[index:])

    def test_unexpected_write_after_refusal_or_stall(self):
        for name in CASES:
            for at in (6, -1, len(expected_accesses(name))):
                rows = expected_accesses(name)
                rows.insert(at, "pci_cfg_write e1000 00:05.0 @0x4 <- 0x403")
                with self.subTest(name=name, at=at), self.assertRaises(RuntimeError):
                    verify_trace(name, rows)

    def test_active_order_and_transient_changes(self):
        rows = expected_accesses("contained")
        drain = rows.index("vtd_reg_write addr 0xfc size 0x4 value 0x90030000")
        denied = rows.index("vtd_dmar_fault sid 0x28 fault 2 addr 0x8000001020 write 0")
        fence = rows.index("pci_cfg_write e1000 00:05.0 @0x4 <- 0x403")
        self.assertLess(drain, denied)
        self.assertLess(denied, fence)
        self.assertIn("ioapic_set_irq vector: 21 level: 0", rows[denied:fence])
        verify_trace("contained", rows[:denied] + ["ioapic_set_irq vector: 0 level: 1"] + rows[denied:])
        for event in ("vtd_reg_write addr 0x18 size 0x4 value 0x0",
                      "ioapic_mem_write ioapic mem write addr 0x10 regsel: 0x24 size 0x4 val 0x0",
                      "pic_ioport_write master 0 addr 0x1 val 0xfb",
                      "ioapic_set_irq vector: 11 level: 1", *active.transfer(0)):
            with self.subTest(event=event), self.assertRaises(RuntimeError):
                verify_trace("contained", rows[:denied] + [event] + rows[denied:])
        for i, j in ((drain, denied), (denied, fence)):
            changed = rows.copy()
            changed[i], changed[j] = changed[j], changed[i]
            with self.assertRaises(RuntimeError):
                verify_trace("contained", changed)


class ActiveSampleTest(unittest.TestCase):
    def setUp(self):
        self.memory = active.image("write_blocked")
        self.registers = {active.VTD + 0x1c: 0xc0000000, active.VTD + 0x20: active.ROOT}
        for bar in active.BARS:
            self.registers.update({bar + 0xd0: 3, bar + 0x3800: 0x1000, bar + 0x3804: 0x80, bar + 0x3808: 128})
        self.registers.update({0x800a0400: 10, 0x800a3810: 1, 0x800a3818: 1})
        self.info = {
            "pic": "pic0: irr=03 imr=ff isr=00\npic1: irr=04 imr=ff isr=00 rr_sel=0 elcr=0c\n" +
                   "".join(f"pin {pin} 0x0000000000010000 edge masked\n" for pin in (10, 11, 21, 22)),
            "lapic": "ISR (none)\nIRR 32\n",
        }

    def command(self, opcode, address, size=None):
        if opcode == "read":
            start = address - active.ROOT
            return int.from_bytes(self.memory[start:start+size], "big")
        self.assertIn(opcode, ("readl", "readq"))
        return self.registers.get(address, 0)

    def sample(self):
        active.observe("write_blocked", self, self.info.__getitem__)

    def test_head_advanced_without_writeback(self):
        self.assertEqual(self.memory[0xa00c], 0)
        self.sample()
        for offset in (0, 0x1280, 0xa00c, 0xb00c, 0xc000, 0xdfff):
            self.memory[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaisesRegex(RuntimeError, "changed table"):
                self.sample()
            self.memory[offset] ^= 1
        for address in (active.VTD + 0xf8, active.VTD + 0x34, 0x800a3810, 0x80083818):
            original = self.registers.get(address, 0)
            self.registers[address] = original ^ 1
            with self.subTest(address=address), self.assertRaises(RuntimeError):
                self.sample()
            self.registers[address] = original

    def test_masked_pending_interrupt_is_required_on_refusal(self):
        for key, old, new in (("pic", "irr=04", "irr=00"), ("pic", "imr=ff", "imr=fb"),
                              ("pic", "edge masked", "edge"), ("lapic", "IRR 32", "IRR 42"),
                              ("lapic", "ISR (none)", "ISR 42")):
            original = self.info[key]
            self.info[key] = original.replace(old, new)
            with self.subTest(change=new), self.assertRaises(RuntimeError):
                self.sample()
            self.info[key] = original


class SnpTest(unittest.TestCase):
    def test_frame_evidence(self):
        header = struct.pack("<IHHIIII", 0xa1b2c3d4, 2, 4, 0, 0, 65536, 1)
        first, last = [struct.pack("<4I", 1, 1, 64, 64) + frame for frame in snp.FRAMES]
        snp.capture(header + first + last)
        snp.capture(header + first, 1)
        for body in (last, first + last):
            with self.assertRaises(RuntimeError):
                snp.capture(header + body, 1)
        for body in (b"", first, last + first, first + first, first + last[:-1],
                     first + last + b"x", last + first + last,
                     first + last[:12] + bytes(4) + last[16:]):
            with self.assertRaises(RuntimeError):
                snp.capture(header + body)

    def setUp(self):
        self.ring = 0x1e000000
        # Wrap through index zero. The two caller pages must be distinct
        # from each other and from both firmware-owned packet copies.
        self.descriptors = bytearray(256)
        self.copies = {}
        for i, frame in enumerate(snp.FRAMES):
            address = self.ring + 4096*(i+1)
            self.copies[address] = frame
            struct.pack_into("<QQ", self.descriptors, (15 if not i else 0)*16, address, 0x10b000040)
        self.registers = {0x3800: self.ring, 0x3810: 1, 0x3818: 1, 0x3808: 256, 0x400: 0x400fa}
        self.data = snp.arena("snp_split")

    def command(self, op, address, size=None):
        if op == "writeq":
            self.assertEqual(address, snp.ACK)
            self.assertIn(size, (2, 3) if self.acks else (1,))
            self.acks.append(size)
            struct.pack_into("<Q", self.data, address - snp.ROOT, size)
            return
        if op == "read":
            if snp.ROOT <= address < snp.ROOT + 3*snp.PAGE:
                offset = address - snp.ROOT
                data = self.data[offset:offset+size]
            else:
                data = self.descriptors if address == self.ring else self.copies[address]
            return int.from_bytes(data, "big")
        self.assertIn(op, ("readl", "readq"))
        return self.registers[address - snp.BARS[0]]

    def late_start(self, name):
        self.acks = []
        self.data = snp.late_arena(name, 1)
        self.registers[0x3810] = self.registers[0x3818] = 0
        self.descriptors[:16] = bytes(16)
        previous = snp.acknowledge(name, self, None)
        self.data = snp.late_arena(name, 2)
        self.registers[0x3810] = self.registers[0x3818] = 1
        self.descriptors[:16] = self.descriptors[-16:]
        self.copies[self.ring+4096] = snp.FRAMES[1]
        return previous

    def test_late_return_and_missing_return_at_wrap(self):
        for name, other in zip(snp.LATE, reversed(snp.LATE)):
            with self.subTest(name=name):
                self.copies[self.ring+4096] = snp.FRAMES[0]
                previous = self.late_start(name)
                with self.assertRaises(RuntimeError):
                    snp.acknowledge(other, self, previous)
                self.assertEqual(self.acks, [1])
                snp.acknowledge(name, self, previous)
                self.assertEqual(self.acks, [1, 2])
                self.assertEqual(self.data, snp.late_arena(name, 3))
                # Release invalidates every firmware-owned packet pointer.
                self.registers[0x3800] = 0
                snp.observe(name, self, 3)
                self.registers[0x3800] = self.ring
                self.data[0] ^= 1
                with self.assertRaises(RuntimeError):
                    snp.observe(name, self, 3)

    def test_no_ack_on_drift_stale_bytes_or_wrong_copy(self):
        name = "snp_late"
        previous = self.late_start(name)
        for array, offset in ((self.data, snp.ACK-snp.ROOT), (self.data, 2*snp.PAGE+24),
                              (self.descriptors, 16), (self.descriptors, 255),
                              (self.registers, 0x3810), (self.registers, 0x3818)):
            array[offset] ^= 1
            with self.assertRaises(RuntimeError):
                snp.acknowledge(name, self, previous)
            array[offset] ^= 1
        self.copies[self.ring+4096] = snp.FRAMES[0]
        with self.assertRaises(RuntimeError):
            snp.acknowledge(name, self, previous)
        struct.pack_into("<Q", self.descriptors, 0, self.ring+8192)
        with self.assertRaisesRegex(RuntimeError, "ring change"):
            snp.acknowledge(name, self, previous)
        self.assertEqual(self.acks, [1])

    def test_split_caller_requires_independent_record(self):
        snp.observe("snp_split", self)
        for other in ("snp_matched", "snp_missing", "snp_unknown"):
            with self.assertRaises(RuntimeError):
                snp.observe(other, self)
        for offset in (0, 4096, 8192, 8192 + 8*7, 12287):
            self.data[offset] ^= 1
            with self.assertRaises(RuntimeError):
                snp.observe("snp_split", self)
            self.data[offset] ^= 1

    def test_guarded_and_missing_return_need_different_receipts(self):
        for name in ("snp_guarded", "snp_stolen"):
            self.acks = []
            self.data = snp.gated_arena(name, 1)
            before = snp.acknowledge(name, self, None)
            self.data = snp.gated_arena(name, 2)
            for offset in (128, *(2*snp.PAGE+i*8 for i in range(13))):
                self.data[offset] ^= 1
                with self.assertRaises(RuntimeError):
                    snp.acknowledge(name, self, before)
                self.data[offset] ^= 1
            self.descriptors[32] ^= 1
            with self.assertRaisesRegex(RuntimeError, "ring change"):
                snp.acknowledge(name, self, before)
            self.descriptors[32] ^= 1
            snp.acknowledge(name, self, before)
            self.assertEqual(self.acks, [1, 2])
            self.assertEqual(self.data, snp.gated_arena(name, 3))
            state = snp.observe(name, self, 3)
            self.assertEqual(state, None if name == "snp_guarded" else before)

    def test_bypassed_sender_veto_even_when_locally_balanced(self):
        for name in ("snp_outside", "snp_hidden"):
            self.acks = []
            self.data = snp.gated_arena(name, 1)
            self.registers[0x3810] = self.registers[0x3818] = 0
            saved = self.descriptors[:16]
            self.descriptors[:16] = bytes(16)
            before = snp.acknowledge(name, self, None)
            self.data = snp.gated_arena(name, 2)
            self.registers[0x3810] = self.registers[0x3818] = 1
            self.descriptors[:16] = saved
            self.descriptors[32] ^= 1
            with self.assertRaisesRegex(RuntimeError, "ring change"):
                snp.acknowledge(name, self, before)
            self.descriptors[32] ^= 1
            after = snp.acknowledge(name, self, before)
            self.assertEqual(self.acks, [1, 3])
            self.assertEqual(snp.observe(name, self, 3), after)
            self.assertEqual(self.data[2*snp.PAGE+12*8], int(name == "snp_hidden"))
            self.assertNotIn("released target", CASES[name][1])

    def test_hardware_disagreement(self):
        for offset in (0x3810, 0x3818, 0x3800, 0x3808, 0x400):
            self.registers[offset] ^= 1
            with self.assertRaises(RuntimeError):
                snp.observe("snp_split", self)
            self.registers[offset] ^= 1
        self.descriptors[12] = 0
        with self.assertRaises(RuntimeError):
            snp.observe("snp_split", self)
        self.descriptors[12] = 1
        for address in (snp.ROOT, self.ring, self.ring+4096, 0x20000000):
            struct.pack_into("<Q", self.descriptors, 0, address)
            with self.assertRaises(RuntimeError):
                snp.observe("snp_split", self)
