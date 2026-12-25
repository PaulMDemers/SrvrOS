import subprocess
import unittest
from unittest.mock import patch

from hardware_air61_read_qualification import qualification_envelope
from test_hardware_haswell_ecam import PIN, SESSION


class PeerTests(unittest.TestCase):
    @patch("pro112_binding.PIN", PIN)
    def test_peer_only(self):
        for mode in ("normal", "native-hhdm", "max", "ad-transition"):
            with self.subTest(mode=mode):
                text = subprocess.check_output(["build/tests/pro112-peer", mode], text=True)
                with self.assertRaises(ValueError):
                    qualification_envelope(text, text, SESSION, pro112=True)
                proof = qualification_envelope(text, text, SESSION, pro112=True, peer=True)
                self.assertEqual((proof["target_reads"], proof["target_writes"]), (0, 0))
                self.assertEqual(len(proof["passes"]), 2)
                for row in proof["passes"]:
                    self.assertTrue(row["retirement_verified"] and row["claim_released"])

    @patch("pro112_binding.PIN", PIN)
    def test_include_all_sampler(self):
        from hardware_air61_register_sample import envelope
        for mode in ("normal", "native-hhdm", "max", "ad-transition"):
            with self.subTest(mode=mode):
                text = subprocess.check_output(["build/tests/pro112-remap", mode], text=True)
                with self.assertRaises(ValueError):
                    envelope(text, text, SESSION, pro112=True)
                with self.assertRaises(ValueError):
                    qualification_envelope(text, text, SESSION, pro112=True, peer=True)
                proof = envelope(text, text, SESSION, pro112=True, peer=True)
                self.assertEqual((proof["target_reads"], proof["target_writes"]), (24, 0))
                self.assertEqual(len(proof["passes"]), 2)
                for row in proof["passes"]:
                    self.assertEqual(len(row["cache_admissions"]), 13)
                    self.assertTrue(row["retirement_verified"] and row["claim_released"])

    def test_terminal_failures(self):
        for mode in ("partial", "unavailable", "zero-ver", "torn", "changed", "deadline", "root", "dirty"):
            with self.subTest(mode=mode):
                text = subprocess.check_output(["build/tests/pro112-remap", mode], text=True)
                self.assertIn("expected terminal poison", text)

    def test_status_never_authorizes_attach(self):
        from pro112_peer import translation
        from hardware_air61_read_qualification import OFFSETS
        for status, expected in [(0, "translation_disabled_at_samples"),
                                 (0xc0000000, "requester_context_unverified")]:
            words = [status, 16, 0xd20080, 0x20660462, 0xd20080, 0, 0xf010da, 0, 0, 0, 0, status]
            sample, result = translation(list(zip(OFFSETS, words)))
            self.assertEqual(result, expected)
            self.assertFalse(sample["hardware_authority"] or sample["root_table_walk_authorized"])
            words[6] ^= 1
            with self.assertRaises(ValueError):
                translation(list(zip(OFFSETS, words)))
