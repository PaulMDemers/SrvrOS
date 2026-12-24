"""Desktop launch records can interleave with the new client's first serial line."""
import unittest

from native_system_smoke import app_exit


class LaunchLogTest(unittest.TestCase):
    marker = b"desktop-bundle: launched id=srvros.terminal root=/fat/apps/Terminal.app\r\n"
    child = b"desktop-launch: app=6 pid=21 exec_us=128067 async=yes\r\n"

    def test_interrupted(self):
        log = self.marker + self.child
        for i in range(len(log)):
            if log[i:i+1] == b"\n":
                continue
            raw = log[:i] + b"deskterm: starting\r\n" + log[i:]
            self.assertEqual(app_exit(raw, b"terminal"), b"deskd: child-exit pid=21 status=0 ")

    def test_wrong_app_or_missing_pid(self):
        for raw in (self.marker, self.marker.replace(b"Terminal", b"Sketch") + self.child,
                    self.marker + self.marker.replace(b"terminal", b"sketch") + self.child,
                    self.marker.replace(b"terminal", b"terminals") + self.child):
            with self.assertRaises(RuntimeError):
                app_exit(raw, b"terminal")


if __name__ == "__main__":
    unittest.main()
