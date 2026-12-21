"""Simulated Air6,2 with the actual display broker and mock desktop."""
import subprocess
import unittest
from air62_map import parse

ID = "0123456789abcdef"


def run(mode):
    return subprocess.check_output(["build/tests/air62-present", mode])


class Present(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = run("ok")

    def test_damage_and_restore(self):
        report = parse(self.data, ID, present=True)
        self.assertEqual(report["review"], [])
        m = report["mapping"]
        self.assertEqual((m["draws"], m["partial"], m["checks"]), (6, 4, 12))
        self.assertEqual((m["flips"], m["restored"]), (7, 2712))

    def test_refuse(self):
        for mode in ("owner", "changed", "wrap", "second", "busy", "no-staging", "client-error", "late"):
            with self.subTest(mode=mode):
                self.assertTrue(parse(run(mode), ID, present=True)["review"])

    def test_retain(self):
        for mode in ("overdue", "guard", "stuck", "miss", "drift", "leak", "restore", "after-restore", "post", "invalidate"):
            with self.subTest(mode=mode):
                self.assertEqual(run(mode), b"")

    def test_receipt(self):
        with self.assertRaises(ValueError):
            parse(self.data, ID, motion=True)
        for key in ("copies", "draws", "final", "plane_writes", "flips", "return_last", "restored",
                    "reservations", "pin", "retired", "checks", "clean", "surface", "partial", "tiles"):
            start = self.data.index(b" "+key.encode()+b"=")+len(key)+2
            with self.subTest(key=key), self.assertRaises(ValueError):
                parse(self.data[:start]+b"ffffffffffffffff"+self.data[start+16:], ID, present=True)


if __name__ == "__main__":
    unittest.main()
