import subprocess
import unittest
from air62_map import parse

ID = "0123456789abcdef"


def run(mode):
    return subprocess.check_output(["build/tests/air62-flip", mode])


class Flip(unittest.TestCase):
    def test_pair(self):
        for mode in ("ok", "above"):
            r = parse(run(mode), ID, flip=True)
            self.assertEqual(r["review"], [])
            self.assertEqual(r["mapping"]["final"], 9)
            self.assertEqual(r["mapping"]["restored"], 1356)

    def test_refuse(self):
        for mode in ("owner", "cache", "flags", "changed", "wrap", "before-wake", "route", "busy", "timeout"):
            with self.subTest(mode=mode):
                r = parse(run(mode), ID, flip=True)
                self.assertTrue(r["review"])
                self.assertEqual(r["mapping"]["plane_writes"], 0)
                if mode in ("changed", "wrap"):
                    self.assertEqual(r["mapping"]["stage"], "frame")

    def test_stop_pinned(self):
        for mode in ("park", "bind", "invalidate", "posting", "miss", "jump", "stall", "stuck", "drift",
                     "restore", "post", "after-restore"):
            with self.subTest(mode=mode):
                self.assertEqual(run(mode), b"")

    def test_evidence(self):
        data = run("ok")
        with self.assertRaises(ValueError):
            parse(data, ID)
        for key in ("copies", "plane_writes", "flips", "private", "final", "latch", "last",
                    "return_latch", "return_last", "private_live", "surface", "restored", "reservations", "retired"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                start = data.index(b" "+key.encode()+b"=")+len(key)+2
                parse(data[:start]+b"ffffffffffffffff"+data[start+16:], ID, flip=True)


if __name__ == "__main__":
    unittest.main()
