import base64
import hashlib
import struct
import unittest
from unittest.mock import patch

import pro112_binding as b


class Binding(unittest.TestCase):
    def test_rollback(self):
        raw = bytes(range(256)) * (b.FULL // 64)
        for n in (0, 1, 2587, 5174, 5175):
            self.assertEqual(b.rehearse(raw, 0x800000, n), n)
        with self.assertRaisesRegex(ValueError, 'bind mismatch'):
            b.rehearse(raw, 0x800000, corrupt=b.FULL-1)
        with self.assertRaisesRegex(ValueError, 'restore mismatch'):
            b.rehearse(raw, 0x800000, corrupt=0)
        for base in (0, 1, 0x7b800000):
            with self.assertRaises(ValueError):
                b.rehearse(raw, base)

    def test_receipts(self):
        raw = bytes([1, 0, 160, 123]) * b.FULL
        log = f"""pro112-ggtt: status=observed reads=1048576 passes=2 hash={b.digest(raw)} writes=0 ownership=0
pro112-owner: candidate=0x800000 rechecked=1 runs=2 emitted=2 aperture_hash={b.digest(raw[:4*b.APERTURE])}
pro112-run: index=0 start=0 pages=65536 raw=0x7ba00001 step=0
pro112-run: index=1 start=65536 pages=458752 raw=0x7ba00001 step=0
pro112-hold: base=0x800000 status=held pages=5175 gpu_writes=0
"""
        proof = b.audit(log)
        self.assertEqual(proof['present'], b.FULL)
        self.assertFalse(proof['hardware_binding_allowed'])
        for old, new in [('ownership=0','ownership=1'), ('0x7ba00001','0x800001'),
                         ('start=65536','start=65537'), ('pages=5175','pages=5174'),
                         ('0x7ba00001','0x7ba00801'), ('runs=2','runs=3')]:
            with self.assertRaises(ValueError):
                b.audit(log.replace(old, new))

    def test_unit(self):
        dmar = bytearray(136)
        dmar[:10] = b'DMAR\x88\x00\x00\x00\x01\x00'
        dmar[9] = -sum(dmar) % 256
        lines = ['pro112-firmware: v=1 status=1 count=1 cap=128 dmar_bytes=136 limit_us=100000 mmio=0 writes=0 ownership=0']
        for phase in range(2):
            meta = struct.pack('<6I3Q', *b.IDENTITY, 1, 4096, 1+phase, 2+phase)
            for key, data in [('meta', meta), ('dmar', dmar), ('map', struct.pack('<3Q',4096,4096,2))]:
                lines.append(f'pro112-firmware-{key}: v=1 phase={phase} data={base64.b64encode(data).decode()}')
        text = '\n'.join(lines+[b.DONE])
        with self.assertRaises(ValueError):
            b.firmware(text)
        with patch.object(b, 'PIN', hashlib.sha256(dmar).hexdigest()):
            self.assertFalse(b.firmware(text)['hardware_authority'])
            for broken in (text.replace('dma=0','dma=1'),text+'\n'+b.DONE,
                           text.replace(lines[2], ''),text.replace('phase=1','phase=0')):
                with self.assertRaises(ValueError):
                    b.firmware(broken)


if __name__ == '__main__':
    unittest.main()
