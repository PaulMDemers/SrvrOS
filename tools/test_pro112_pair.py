import struct
import unittest
from unittest.mock import patch

import pro112_lease as lease
import pro112_pair as pair


class Pair(unittest.TestCase):
    def test_split(self):
        base = 0x800000
        original = b''.join(struct.pack('<I', 0x7ba00001+i*4096) for i in range(8704))
        scratch = struct.pack('<I', 0x7ba00001)
        original += scratch*(524288-8704)
        with patch.object(lease, 'reconstruct', return_value=(original, base)) as decode:
            result = lease.plan('boot', surfaces=2)
            decode.assert_called_once_with('boot', pages=10350)
        # Build independent runs with a full 969-entry tail after each surface.
        payload = b''.join(struct.pack('<I', base+i*4096+1) for i in range(10350))
        cut = 5175*4
        self.assertEqual(result['bound'], lease.digest(scratch+payload[:cut]+scratch*969+
                                                       payload[cut:]+scratch*970))
        self.assertEqual(result['restored'], lease.digest(scratch*12290))
        self.assertNotEqual(result['bound'], lease.digest(scratch+payload+scratch*1939))

    def test_recipe(self):
        cmd = ('srvros.storage=ram srvros.workspace-volume=0e535900 srvros.trackpad=gestures '
               'srvros.desktop=retina-trial srvros.desktop-release=1234567890abcdef '
               'srvros.vtd-window=pro112-read-only srvros.pro112-pair=once')
        boot, final = 'cmdline: '+cmd, 'retina-trial: boot options='+cmd
        pair.check_recipe(boot, final)
        for bad in (boot.replace('pair','flip'), boot+' extra', boot+'\npro112-park: v=1'):
            with self.assertRaises(ValueError):
                pair.check_recipe(bad, final)
        with self.assertRaises(ValueError):
            pair.check_recipe(boot, final+'\npro112-retain: released=0')
