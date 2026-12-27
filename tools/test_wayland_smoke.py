"""Serial evidence from a desktop and its clients can share a line."""
import unittest

from wayland_smoke import check_retirements, check_window_lifetimes


class RetirementTest(unittest.TestCase):
    def setUp(self):
        self.complete = b''.join(
            b'deskd: retired pid=%d\r\ndeskd: child-exit pid=%d status=0 tick=42\r\n' % (pid, pid)
            for pid in (12, 10, 16))

    def test_preempted(self):
        check_retirements(self.complete)
        split = self.complete.replace(
            b'retired pid=12', b'retireapp-timing: pid=12 role=2 window=1 stage=close-ack\r\n'
            b'text-runtime: closed window=1 bytes=0\r\nd pid=12')
        split = split.replace(b'pid=16\r\n', b'pid=wayland: child reaped status=0\r\n16\r\n')
        split = split.replace(b'deskd: retired pid=10', b'deskdwayland: child reaped status=0\r\n: retired pid=10')
        check_retirements(split)

    def test_incomplete(self):
        for old, new in [(b'retired pid=12', b''), (b'retired pid=10', b'retired pid=11'),
                         (b'pid=12 status=0', b'pid=12 status=1'),
                         (b'pid=16\r\n', b'pid=unknown message\r\n16\r\n')]:
            with self.subTest(new=new), self.assertRaises(RuntimeError):
                check_retirements(self.complete.replace(old, new))


class WindowLifetimeTest(unittest.TestCase):
    complete = (b'desktop-launch: app=0 pid=15 exec_us=300 async=yes\r\n'
                b'deskd: opened pid=15 window=0 id=1 parent=0\r\n'
                b'desktop-launch: app=2 pid=17 exec_us=900 async=yes\r\n'
                b'app-timing: pid=17 role=2 window=1 stage=canvas-adopt edge=end\r\n'
                b'deskd: child-exit pid=17 status=0 tick=40\r\n'
                b'deskd: child-exit pid=15 status=0 tick=42\r\n')
    split = complete.replace(b'pid=17 exec_us=',
                             b'pid=1app-timing: pid=17 role=2 window=0 stage=main-entry\r\n'
                             b'app-phase-sched: pid=17 role=2 window=0 stage=document7 exec_us=')

    def test_launch_interrupted_by_text(self):
        check_window_lifetimes(self.complete)
        check_window_lifetimes(self.split)

    def test_invalid_launch(self):
        for old, new in [(b'document7', b'document8'), (b'async=yes', b'async=no'),
                         (b'app-phase-sched:', b'unrelated:'), (b'canvas-adopt', b'other'),
                         (b'pid=17 status=0', b'pid=17 status=1')]:
            with self.subTest(new=new), self.assertRaises(RuntimeError):
                check_window_lifetimes(self.split.replace(old, new))


if __name__ == '__main__':
    unittest.main()
