import unittest
from pro112_broker import verify

LOG = """pro112-client: frames=180 moves=179 reaped=1 errors=0
pro112-broker: v=1 vm=0 prepared=1 excluded=1 pid=1 begins=1 damage=133220 frames=180 tiles=94862 audits=8 ends=1 fault=0
pro112-broker-end: exited=1 status=0 clean=1 stale_denied=1 staging_free=1 freed=1 gpu_writes=0
"""


class Broker(unittest.TestCase):
    def test_native_and_vm(self):
        self.assertTrue(verify(LOG)['clean'])
        self.assertEqual(verify(LOG.replace('vm=0','vm=1'), vm=True)['frames'], 180)
        with self.assertRaises(ValueError):
            verify(LOG, vm=True)

    def test_fail_closed(self):
        for key in ('reaped','moves','prepared','excluded','pid','begins','damage','frames','tiles',
                    'audits','ends','fault','stale_denied','staging_free','freed','gpu_writes','status'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify(LOG.replace(key+'=', key+'=-'))
        with self.assertRaises(ValueError):
            verify(LOG+LOG)
