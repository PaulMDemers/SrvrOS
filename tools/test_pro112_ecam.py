"""Exercise Pro ECAM binary receipts produced by the real kernel formatter."""
import struct
import subprocess
import unittest
from unittest.mock import patch

from hardware_haswell_ecam import blob, decode
from pro112_ecam import early
from test_hardware_haswell_ecam import PIN, SESSION


class ProEcam(unittest.TestCase):
    def test_round_trip(self):
        for mode in ('default', 'max', '2m', '1g'):
            text = subprocess.check_output(['build/tests/pro112-profile', mode], text=True)
            with self.assertRaises(ValueError):
                early(text, text, SESSION)  # Production pin rejects synthetic DMAR.
            with patch('pro112_binding.PIN', PIN):
                proof, _ = early(text, text, SESSION)
                self.assertEqual(sum(bool(x) for x in proof['pd']), 78)
                self.assertEqual(proof['policy'][0][-2], 8)
                self.assertEqual(proof['cpus'][0]['raw'][3], 0x40661)
                with self.assertRaises(ValueError):
                    early(text, text.replace('saved=1', 'saved=0'), SESSION)
                with self.assertRaises(ValueError):
                    early(text, text, SESSION[:-1]+'1')

    def test_corrupt_receipt(self):
        text = subprocess.check_output(['build/tests/pro112-profile'], text=True)
        raw, _, _ = blob(text, pro112=True)
        with self.assertRaises(ValueError):
            decode(raw)  # Air v5 must never accept the Pro wire format.
        with self.assertRaises(ValueError):
            blob(text)
        with patch('pro112_binding.PIN', PIN):
            proof, _ = early(text, text, SESSION)
            policy = raw.index(struct.pack('<13I6Q', *proof['policy'][0]))
            pd = raw.index(struct.pack('<512Q', *proof['pd']))
            for offset in (pd, pd+77*8, pd+78*8, policy+10*4, policy+12*4+1,
                           policy+13*4+4*8):
                damaged = bytearray(raw)
                damaged[offset] ^= 1
                with self.assertRaises(ValueError):
                    decode(bytes(damaged), pro112=True)


if __name__ == '__main__':
    unittest.main()
