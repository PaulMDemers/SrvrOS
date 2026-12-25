"""Serial evidence from a desktop and its clients can share a line."""
import unittest

from wayland_smoke import check_retirements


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
        check_retirements(split)

    def test_incomplete(self):
        for old, new in [(b'retired pid=12', b''), (b'retired pid=10', b'retired pid=11'),
                         (b'pid=12 status=0', b'pid=12 status=1'),
                         (b'pid=16\r\n', b'pid=unknown message\r\n16\r\n')]:
            with self.subTest(new=new), self.assertRaises(RuntimeError):
                check_retirements(self.complete.replace(old, new))


if __name__ == '__main__':
    unittest.main()
