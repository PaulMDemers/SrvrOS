"""The two Haswell observers share decoding but never exchange machine pins."""
import struct
import unittest

from haswell_inventory import review
from unittest.mock import patch

import pro112_binding as pro
from hardware_haswell_cache import cache_result
from test_hardware_haswell_cache import fixture, mutate


def pro_fixture():
    text, pin = fixture()
    for phase in (0, 1):
        for name in ('hsw-firmware', 'hcache-firmware-post'):
            for i, value in enumerate(pro.IDENTITY):
                text = mutate(text, f'{name}-meta: v=1 phase={phase}', '<6I3Q', i, value)
        text = mutate(text, f'hsw-cache-cpu: v=1 phase={phase}', '<6I11Q4I43Q', 3, 0x40661)
    return (text.replace('hsw-firmware', 'pro112-firmware')
            .replace('laptop-capture: completed=yes', pro.CACHE_DONE)), pin


class ProCache(unittest.TestCase):
    def test_air62_inventory_never_borrows_air61_approval(self):
        def row(slot, device, subsystem):
            return dict(address='0000:00:' + slot, properties=dict(
                vendor='8086', device=device, subsystem_vendor='106b',
                subsystem_device=subsystem, revision='09', **{'class': '030000'}))
        model = 'MacBookAir6,2'
        topo = dict(board=dict(board_vendor='Apple Inc.', board_name='Mac-7DF21CB3ED6977E5',
                               board_version=model),
                    pci=[row('00.0','0a04','011b'), row('02.0','0a26','011b'), row('1f.0','9c43','011b')])
        cpu = {'vendor_id':'GenuineIntel', 'cpu family':6, 'model':69, 'stepping':1,
               'flags':'msr mtrr pat'}
        raw = bytearray(136)
        raw[:19] = b'DMAR\x88\0\0\0\1\0APPLE HSW'
        raw[36:38] = bytes([38, 1])
        struct.pack_into('<HHHHQ',raw,48,0,24,0,0,0xfed90000)
        struct.pack_into('<HHHHQ',raw,72,0,32,1,0,0xfed91000)
        struct.pack_into('<HHHHQQ',raw,104,1,32,0,0,0x70000000,0x71ffffff)
        raw[64:72] = raw[128:] = bytes([1,8,0,0,0,0,2,0])
        raw[9] = -sum(raw) % 256
        proof = review(model, topo, cpu, raw)
        self.assertFalse(proof['known_pin'] or proof['native_mapping_authorized'])
        with self.assertRaisesRegex(ValueError, 'board mismatch'):
            review('MacBookAir6,1', topo, cpu, raw)
        raw[70] += 1
        raw[9] = (raw[9]-1) % 256
        with self.assertRaisesRegex(ValueError, 'scope'):
            review(model, topo, cpu, raw)

    def test_profile_isolation(self):
        text, pin = pro_fixture()
        with self.assertRaises(ValueError):
            pro.cache_proof(text)
        with patch.object(pro, 'PIN', pin), patch('hardware_haswell_firmware.PIN', pin):
            air, _ = fixture()
            self.assertIsNone(cache_result(text))
            with self.assertRaises(ValueError):
                pro.cache_proof(air)
            self.assertEqual(cache_result(air)['status'], 'OBSERVED_CONTEXT')
            proof = pro.cache_proof(text)
            self.assertEqual(len(proof['walks']), 8)
            self.assertEqual(proof['vt_d_reads'], 0)
            self.assertFalse(proof['native_mapping_authorized'])
            self.assertFalse(proof['ownership'])
            self.assertEqual(proof['cpu_samples'][0]['raw'][3], 0x40661)
            for board in (0x011a106b, 0x011b106b):
                bad = mutate(air, 'hsw-firmware-meta: v=1 phase=0', '<6I3Q', 2, board)
                if board == 0x011b106b:
                    self.assertIsNone(cache_result(bad))
                for name in ('pro112-firmware', 'hcache-firmware-post'):
                    with self.assertRaises(ValueError):
                        pro.cache_proof(mutate(text, name+'-meta: v=1 phase=1', '<6I3Q', 2, board))

    def test_refusals(self):
        text, pin = pro_fixture()
        with patch.object(pro, 'PIN', pin):
            for broken in (
                text.replace('cache=1', 'cache=0'), text + pro.CACHE_DONE + '\n',
                text.replace('hcache-firmware-post:', 'missing:'),
                text.replace('mappings=0', 'mappings=1'),
                mutate(text, 'hsw-cache-cpu: v=1 phase=0', '<6I11Q4I43Q', 3, 0x40651),
                mutate(text, 'hsw-cache-walk: v=1 phase=1 edge=1 alias=0', '<10Q3I', 2, 0xfed90000),
                mutate(text, 'hsw-cache-cpu: v=1 phase=1', '<6I11Q4I43Q', 7, 0),
            ):
                with self.assertRaises(ValueError):
                    pro.cache_proof(broken)


if __name__ == '__main__':
    unittest.main()
