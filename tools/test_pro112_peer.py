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
