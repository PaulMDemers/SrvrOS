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

    def test_queue(self):
        line = 'pro112-queue: ready=1 unique=500 replay=300 native=0'
        log = LOG.replace('vm=0','vm=1').replace('pro112-broker:', line+'\npro112-queue-end: freed=1\npro112-broker:')
        self.assertEqual(verify(log, vm=True, queued=True)['unique'],500)
        for bad in ('ready=1','unique=500','replay=300','native=0','freed=1'):
            with self.assertRaises(ValueError):
                verify(log.replace(bad,'invalid'), vm=True, queued=True)

    def test_live(self):
        log = LOG.replace('pro112-client: frames=180 moves=179', 'pro112-drag: frames=180 moves=13 releases=1')
        log = 'pro112-repeat: frames=100\npro112-live-input: ready=1\n' + log.replace('gpu_writes=0','live=1')
        log += 'pro112-live: submitted=180 checkpoints=360 returned=1 compared=1 retired=1 uncertain=0\n'
        self.assertTrue(verify(log, live=True)['interactive'])
        self.assertFalse(verify(log.replace('moves=13','moves=0'), live=True)['interactive'])
        for key in ('ready','submitted','checkpoints','returned','compared','retired','uncertain','live=1'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify(log.replace(key,'invalid'), live=True)

    def test_involuntary_exit(self):
        log = """deskd: gfx-present begin
deskd: ready; independent clients, sealed surfaces
run: pid=1 exited status=137
pro112-broker: v=1 vm=1 prepared=1 excluded=1 pid=1 begins=1 damage=911 frames=90 tiles=11330 audits=5 ends=1 fault=0
pro112-forced: frame=90 signal=1 cleanup=1 automatic=1 idle=1
pro112-repeat: frames=0
pro112-broker-end: exited=0 status=137 clean=1 stale_denied=1 staging_free=1 freed=1 live=0
"""
        self.assertTrue(verify(log,vm=True,forced=True)['automatic'])
        for key in ('signal=1','frame=90','cleanup=1','automatic=1','idle=1','status=137','freed=1','ends=1'):
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify(log.replace(key,'invalid'), vm=True,forced=True)
        with self.assertRaises(ValueError):
            verify('deskd: gfx-present end\n'+log,vm=True,forced=True)

    def test_apps_timed_exit(self):
        log = """pro112-live-input: ready=1
deskd: gfx-present begin
pro112-apps-ready: help=4 text=5 x=56 y=88
pro112-apps: frames=582 moves=103 drops=2 switches=2 buttons=1 elapsed_us=14563673 reaped=2 errors=0 clean=1
run: pid=1 exited status=0
pro112-tree: peak=6 remaining=0 retired=1
pro112-live: submitted=582 checkpoints=1164 returned=1 compared=1 retired=1 uncertain=0
pro112-broker: v=1 vm=0 prepared=1 excluded=1 pid=1 begins=1 damage=270740 frames=582 tiles=219011 audits=21 ends=1 fault=0
pro112-repeat: frames=1
pro112-broker-end: exited=1 status=0 clean=1 stale_denied=1 staging_free=1 freed=1 live=1
"""
        def held(data):
            return verify(data, apps=True, held_exit=True)
        self.assertEqual(held(log)['buttons'], 1)
        extended = 'gap112-profile: seconds=20 limit=1250 unit_us=8\n'+log.replace('14563673','20012345')
        self.assertEqual(held(extended)['elapsed_us'], 20012345)
        minute = extended.replace('20 limit=1250','60 limit=3700').replace('20012345','60012345')
        self.assertEqual(held(minute)['elapsed_us'], 60012345)
        for bad in [minute.replace('60012345','59999999'), minute.replace('60012345','63000001'),
                    minute.replace('3700','1250'), minute.replace('seconds=60','seconds=20'),
                    extended.replace('20012345','19999999'), extended.replace('20012345','23000001'),
                    extended.replace('1250','1251'), log.replace('14563673','20012345')]:
            with self.assertRaises(ValueError):
                held(bad)
        with self.assertRaises(ValueError):
            verify(log, apps=True)
        self.assertEqual(verify(log.replace('buttons=1','buttons=0'), apps=True)['buttons'], 0)
        for before, after in [('buttons=1','buttons=0'), ('buttons=1','buttons=2'), ('text=5','text=4'),
                              ('remaining=0','remaining=1'), ('reaped=2','reaped=1'), ('retired=1','retired=0'),
                              ('checkpoints=1164','checkpoints=1163'), ('audits=21','audits=20'),
                              ('status=0','status=137'), ('staging_free=1','staging_free=0')]:
            with self.subTest(before=before), self.assertRaises(ValueError):
                held(log.replace(before, after))
        vm = log.replace('vm=0','vm=1').replace('live=1','live=0')
        with self.assertRaises(ValueError):
            verify(vm, apps=True, vm=True, held_exit=True)
        self.assertNotIn('buttons', verify(vm.replace('buttons=1','buttons=0'), apps=True, vm=True))
