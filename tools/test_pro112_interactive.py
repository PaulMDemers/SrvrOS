import unittest

from pro112_broker import verify
from pro112_wake import interactive_motion

SESSION = """pro112-live-input: ready=1
deskd: gfx-present begin
pro112-desktop-ready: text=4 x=32 y=64
pro112-desktop: frames=4500 moves=75 reused=73 drops=1 switches=2 elapsed_us=90000000 reaped=2 errors=0 exit=1 clean=1
run: pid=1 exited status=0
pro112-tree: peak=5 remaining=0 retired=1
pro112-live: submitted=4500 checkpoints=9000 returned=1 compared=1 retired=1 uncertain=0
pro112-broker: v=1 vm=0 prepared=1 excluded=1 pid=1 begins=1 damage=120845 frames=4500 tiles=121561 audits=152 ends=1 fault=0
pro112-repeat: frames=10
pro112-broker-end: exited=1 status=0 clean=1 stale_denied=1 staging_free=1 freed=1 live=1
"""
MOTION = """pro112-motion: v=1 arms=4501 latches=4501 spans=4502 pages=5303 count0=5 count1=4506 first=100 last=5500
pro112-latches: one=4499 two=2 three=0 four=0 restored=3"""


class Interactive(unittest.TestCase):
    def test_user_exit(self):
        self.assertEqual(verify(SESSION, interactive=True)['frames'], 4500)
        for bad in ('exit=1', 'reaped=2', 'returned=1', 'compared=1', 'retired=1', 'staging_free=1',
                    'freed=1', 'audits=152', 'checkpoints=9000', 'remaining=0', 'uncertain=0'):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                verify(SESSION.replace(bad, bad.split('=')[0]+('=0' if bad=='reaped=2' else '=9')), interactive=True)
        for mode in ('apps','queued','live','forced','held_exit'):
            with self.assertRaises(ValueError):
                verify(SESSION, interactive=True, **{mode:True})

    def test_plane_summary(self):
        self.assertEqual(interactive_motion(MOTION.splitlines(),4500)['latches'],[4499,2,0,0])
        for bad in ('restored=3', 'one=4499', 'latches=4501', 'count1=4506', 'spans=4502', 'last=5500'):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                interactive_motion(MOTION.replace(bad, bad.split('=')[0]+'=1').splitlines(),4500)
