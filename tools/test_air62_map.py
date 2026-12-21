import subprocess
import unittest
from air62_map import parse

ID = "0123456789abcdef"


def run(mode):
    return subprocess.check_output(["build/tests/air62-map", mode])


class Rehearsal(unittest.TestCase):
    def test_reverse_restore(self):
        r = parse(run("ok"), ID)
        self.assertEqual(r["review"], [])
        self.assertEqual(r["mapping"]["restored"], 1356)
        self.assertEqual(r["mapping"]["compares"], 2)

    def test_refuse(self):
        for mode, stage in (("owner", "owner"), ("firmware", "firmware"), ("cache", "private"),
                            ("reserved", "layout"), ("layout", "layout"), ("journal", "journal"),
                            ("route", "route"), ("busy", "engine"), ("timeout", "engine")):
            with self.subTest(mode=mode):
                r = parse(run(mode), ID)
                self.assertTrue(r["review"])
                self.assertEqual(r["mapping"]["stage"], stage)
                self.assertEqual(r["mapping"]["bound"], 0)

    def test_uncertain(self):
        for mode in ("park", "bind", "restore", "invalidate", "post"):
            with self.subTest(mode=mode):
                self.assertEqual(run(mode), b"")

    def test_bad_receipt(self):
        data = run("ok")
        for bad in (data[:-1], data.replace(b"flips=0", b"flips=1"), data.replace(b"plane_writes=0", b"plane_writes=1"),
                    data.replace(b"054c invalidate", b"054b invalidate"), data.replace(b"0014 compares", b"0013 compares"),
                    data.replace(b"000760 w=", b"000768 w=", 1), data.replace(b"stage=restored", b"stage=route")):
            with self.assertRaises(ValueError):
                parse(bad, ID)


if __name__ == "__main__":
    unittest.main()
