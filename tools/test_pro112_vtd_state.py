import subprocess
import unittest
from unittest.mock import patch

from hardware_air61_register_sample import envelope
from pro112_vtd_state import decode, table_layout
from test_hardware_haswell_ecam import PIN, SESSION


def fixture(mode):
    return subprocess.check_output(["build/tests/pro112-vtdstate", mode], text=True)


class StateTests(unittest.TestCase):
    @patch("pro112_binding.PIN", PIN)
    def test_isolated_scenario(self):
        for mode in ("normal", "native-hhdm", "max", "ad-transition"):
            with self.subTest(mode=mode):
                text = fixture(mode)
                with self.assertRaises(ValueError):
                    envelope(text, text, SESSION, pro112=True, peer=True)
                with self.assertRaises(ValueError):
                    envelope(text, text, SESSION, pro112=True, vtd_state=True)
                proof = envelope(text, text, SESSION, pro112=True, peer=True, vtd_state=True)
                self.assertEqual((proof["target_reads"], proof["target_writes"]), (54, 0))
                self.assertFalse(proof["ownership"] or proof["hardware_authority"])
                self.assertEqual(len(proof["passes"]), 2)
                for row in proof["passes"]:
                    self.assertEqual(len(row["cache_admissions"]), 28)
                    self.assertTrue(row["retirement_verified"] and row["claim_released"])
                    record = decode(row["raw_sample"])
                    self.assertTrue(record["queue_offsets_equal"])
                    self.assertEqual(record["registers"], {"FSTS": "0x0", "IQH": "0x40", "IQT": "0x40",
                                                           "IQA": "0x2100000", "IRTA": "0x2200007"})
                    self.assertFalse(record["firmware_release_proven"] or record["prior_work_drained"] or
                                     record["writes_authorized"] or record["continuous_isolation_proven"])

    @patch("pro112_binding.PIN", PIN)
    def test_decode_bounds(self):
        text = fixture("normal")
        proof = envelope(text, text, SESSION, pro112=True, peer=True, vtd_state=True)
        rows = proof["passes"][0]["raw_sample"]
        for i, (offset, value) in enumerate(rows):
            for replacement in ((offset ^ 4, value), (offset, 0xffffffff)):
                with self.subTest(slot=i), self.assertRaises(ValueError):
                    decode(rows[:i]+[replacement]+rows[i+1:])
        for i in (1, 3, 6, 9, 11, 15, 18, 21, 24, 25, 26):
            offset, value = rows[i]
            with self.subTest(slot=i), self.assertRaises(ValueError):
                decode(rows[:i]+[(offset, value ^ 1)]+rows[i+1:])
        with self.assertRaises(ValueError):
            decode(rows[:-1])
        changed = rows.copy()
        changed[17] = (0x88, 80)
        changed[12] = changed[25] = (0x34, 2)
        state = decode(changed)
        self.assertTrue(state["fault_status_nonzero"])
        self.assertFalse(state["queue_offsets_equal"] or state["prior_work_drained"])

    @patch("pro112_binding.PIN", PIN)
    def test_table_layout(self):
        text = fixture("normal")
        proof = envelope(text, text, SESSION, pro112=True, peer=True, vtd_state=True)
        rows = proof["passes"][0]["raw_sample"].copy()
        base = 0x2000000 - 4096
        for slot in (14, 17, 20):
            rows[slot] = (rows[slot][0], 0)
        rows[23] = (0xb8, base | 7)
        catalog = [(base, 8192, 1)]
        layout = table_layout(rows, catalog)
        self.assertTrue(layout["matches_returned_layout"])
        self.assertEqual((layout["interrupt_entries"], layout["interrupt_bytes"]), (256, 4096))
        self.assertFalse(any(layout[key] for key in ("table_contents_verified", "cold_install_eligible",
                                                      "firmware_release_proven", "writes_authorized")))
        self.assertEqual(layout, table_layout(rows, [(base, 4096, 1), (base+4096, 4096, 1)]))
        for bad in ([], [(base+1, 8191, 1)], [(base, 8191, 1)], [(base, 8192, 0)],
                    [(base, 8192, 1), (base+4095, 1, 1)], [(base, 4096, 1), (base+4096, 4096, 5)]):
            with self.subTest(bad=bad):
                self.assertFalse(table_layout(rows, bad)["matches_returned_layout"])
        for bits in (0, 6, 8, 15, 0x17, 0x807, 1 << 39):
            altered = rows.copy()
            altered[23] = (0xb8, (base | bits) & 0xffffffff)
            altered[22] = altered[24] = (0xbc, bits >> 32)
            changed = table_layout(altered, catalog)
            self.assertFalse(changed["matches_returned_layout"])
            if bits == 8:
                self.assertFalse(changed["distinct_extents"])
        for i in (12, 14, 17, 20):
            altered = rows.copy()
            altered[i] = (rows[i][0], 16)
            if i == 12:
                altered[25] = altered[12]
            self.assertFalse(table_layout(altered, catalog)["matches_returned_layout"])

    def test_failed_reads(self):
        for at in range(1, 55):
            with self.subTest(at=at):
                self.assertIn(f"expected terminal poison calls={at} ", fixture(f"loss-{at}"))
        for at in (2, 4, 7, 10, 16, 19, 22, 25, 26, 27, *range(28, 55)):
            with self.subTest(at=at):
                self.assertIn("expected terminal poison", fixture(f"drift-{at}"))
