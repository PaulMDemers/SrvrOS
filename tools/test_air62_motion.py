import subprocess
import unittest
from air62_map import parse

ID = "0123456789abcdef"


def run(mode):
    return subprocess.check_output(["build/tests/air62-motion", mode])


class Motion(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = run("ok")

    def test_motion(self):
        report = parse(self.data, ID, motion=True)
        self.assertEqual(report["review"], [])
        m = report["mapping"]
        self.assertEqual(m["missed_refreshes"], 0)
        self.assertEqual(m["late_latches"], 0)
        self.assertEqual(m["restored"], 2712)
        self.assertEqual([f["live"] for f in m["frames"]], [0x14000000, 0x14800000]*90+[0])

    def test_late(self):
        report = parse(run("late"), ID, motion=True)
        self.assertEqual(report["review"], ["motion cadence"])
        m = report["mapping"]
        self.assertEqual(m["missed_refreshes"], 1)
        self.assertEqual(m["late_latches"], 1)

    def test_refuse(self):
        for mode in ("owner", "cache", "changed", "wrap", "second", "reserved", "route", "busy", "timeout"):
            with self.subTest(mode=mode):
                report = parse(run(mode), ID, motion=True)
                self.assertTrue(report["review"])
                self.assertEqual(report["mapping"]["flips"], 0)

    def test_retain(self):
        for mode in ("guard", "pte", "lost", "stuck", "jump", "miss", "drift", "stall", "restore",
                     "after-restore", "post", "invalidate", "posting", "bind"):
            with self.subTest(mode=mode):
                self.assertEqual(run(mode), b"")

    def test_receipt(self):
        with self.assertRaises(ValueError):
            parse(self.data, ID, flip=True)
        for key in ("copies", "draws", "final", "plane_writes", "flips", "return_last", "restored",
                    "reservations", "pin", "retired"):
            start = self.data.index(b" "+key.encode()+b"=")+len(key)+2
            with self.subTest(key=key), self.assertRaises(ValueError):
                parse(self.data[:start]+b"ffffffffffffffff"+self.data[start+16:], ID, motion=True)
        start = self.data.index(b"trace ")+6
        for idx in (0, 22+8, 22*79+16, 22*102+17, 22*181-1):
            pos = start+idx
            with self.subTest(idx=idx), self.assertRaises(ValueError):
                parse(self.data[:pos]+b"f"+self.data[pos+1:], ID, motion=True)


if __name__ == "__main__":
    unittest.main()
