import unittest

from pro112_wake import HEADER, OFFSETS, observation


def fixture():
    values = [0]*12+[32, 32, 0x1ef0000, 0xf001, 0, 512, 32, 0, 0, 0]
    state = 'pro112-wake-state: start=100 end=500 acquire=1 release=2'
    for name, v in zip(('first_req', 'first_ack', 'on_req', 'on_ack', 'thread', 'final_req', 'final_ack'),
                       (1, 1, 1, 1, 0, 0, 0), strict=True):
        state += f' {name}={v:#018x}'
    rows = ['pro112-fw-word: phase=1 index=12 value=0', HEADER, state]
    for p in range(2):
        for j, offset in enumerate(OFFSETS):
            rows.append(f'pro112-engine: phase={p} index={j} offset={offset:#018x} value={values[j]:#018x}')
    return '\n'.join(rows+['pro112-gt-auto: desktop=0 saving=1'])


class Wake(unittest.TestCase):
    def test_verified(self):
        log = fixture()
        result = observation(log, log)
        self.assertEqual([k for k, v in result['rings'].items() if v['enabled']], ['BCS'])
        self.assertTrue(result['blitter']['idle_bit'])
        self.assertFalse(result['hardware_ownership'])

    def test_incomplete(self):
        log = fixture()
        for a, b in [('writes=2', 'writes=3'), ('released=1', 'released=0'), ('retired=8', 'retired=7'),
                     ('end=500', 'end=15200'), ('release=2', 'release=4097'), ('index=21', 'index=20'),
                     ('0x000000000000f001', '0x000000000000f000'), ('before=1', 'before=0'),
                     ('thread=0x0', 'thread=0x1'), ('first_ack=0x0000000000000001', 'first_ack=0x0000000000000000'),
                     ('final_ack=0x0000000000000000', 'final_ack=0x0000000000000001')]:
            bad = log.replace(a, b, 1)
            with self.assertRaises(ValueError):
                observation(bad, bad)
            with self.assertRaises(ValueError):
                observation(log, bad)

    def test_blitter(self):
        import struct
        from unittest.mock import patch
        from pro112_wake import BCS_HEADER, BCS_OFFSETS, BCS_STATUS, backing, blitter_profile
        words = [0]*12+[32, 32, 0x3ef0000, 0xf001, 0, 512, 32, 0, 0, 0, 0, 21, 0, 0, 0, 0]
        self.assertEqual(blitter_profile(words)['fifo_free'], 21)
        for i in range(len(words)):
            bad = words[:]
            bad[i] ^= 1
            with self.assertRaises(ValueError):
                blitter_profile(bad)
        table = bytearray(2097152)
        for i in range(0x3ef0, 0x3f00):
            struct.pack_into('<I', table, i*4, 0x7ba00001+i*4096)
        rows = fixture().splitlines()[:3]
        rows[1:2] = [BCS_HEADER, BCS_STATUS]
        for p in range(2):
            for j, offset in enumerate(BCS_OFFSETS):
                rows.append(f'pro112-engine: phase={p} index={j} offset={offset:#018x} value={words[j]:#018x}')
        log = '\n'.join(rows+['pro112-gt-auto: desktop=0 saving=1'])
        with patch('pro112_wake.reconstruct', return_value=(table, 0)):
            self.assertEqual(observation(log, log)['blitter']['position'], '0x20')
            for a, b in [('profile=1', 'profile=0'), ('backing=1', 'backing=0'),
                         ('index=27', 'index=26'), ('0x0000000000000015', '0x0000000000000014')]:
                bad = log.replace(a, b)
                with self.assertRaises(ValueError):
                    observation(bad, bad)
        for i in (0, 0x3ef0, 524287):
            saved = table[i*4:i*4+4]
            struct.pack_into('<I', table, i*4, 0x7f8ff001)
            with self.assertRaises(ValueError):
                backing(table)
            table[i*4:i*4+4] = saved
