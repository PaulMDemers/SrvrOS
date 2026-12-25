"""Reject handoff traces that look good only at the final sample."""
import unittest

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
