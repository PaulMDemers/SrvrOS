import subprocess
import unittest
from air62_scanout import parse

ID = "0123456789abcdef"
HARNESS = "build/tests/air62-scanout"


class Scanout(unittest.TestCase):
    def setUp(self):
        self.data = subprocess.check_output([HARNESS])

    def test_retirement(self):
        for failure in ("map", "unmap"):
            self.assertEqual(subprocess.check_output([HARNESS, failure]), b"")

    def test_wrap(self):
        summary = parse(self.data, ID)
        self.assertEqual(summary["review"], [])
        self.assertEqual(summary["estimated_hz"], [60, 60])

    def test_refusal(self):
        header = self.data.splitlines()[0].replace(b"sampled", b"route")
        header = header.replace(b"004b samples", b"0001 samples").replace(b"0003 writes", b"0000 writes")
        self.assertEqual(parse(header + b"\nend\n", ID)["review"], ["route"])

    def test_unstable(self):
        data = self.data.replace(b"001800 linear", b"001840 linear", 1)
        self.assertIn("unstable stride", parse(data, ID)["review"])

    def test_backing(self):
        data = subprocess.check_output([HARNESS, "backing"])
        result = parse(data, ID, True)
        self.assertEqual(result["review"], [])
        self.assertEqual(result["backing"]["buffer_bytes"], 5554176)
        self.assertFalse(result["backing"]["ownership"])
        for bad in (self.data, data.replace(b"ownership=0", b"ownership=1"),
                    data.replace(b"000408 words", b"000407 words"),
                    data.replace(b"00054c stolen", b"000546 stolen"),
                    data.replace(b"00800000 ownership", b"00801000 ownership")):
            with self.assertRaises(ValueError):
                parse(bad, ID, True)

    def test_backing_refusal(self):
        for mode, reason in (("bridge", "bridge"), ("reservation", "reservation"),
                             ("scratch", "scratch"), ("ram", "ram"), ("front", "front"),
                             ("occupied", "occupied"), ("alias", "ram"), ("change", "table")):
            with self.subTest(mode=mode):
                result = parse(subprocess.check_output([HARNESS, mode]), ID, True)
                self.assertEqual(result["review"], [reason])
                self.assertNotIn("ram_candidates", result["backing"])
        self.assertEqual(subprocess.check_output([HARNESS, "retire"]), b"")

    def test_invalid(self):
        for data in (self.data[:-1], self.data * 2, self.data.replace(ID.encode(), b"a"*16),
                     self.data.replace(b"writes=0", b"writes=1"), self.data.replace(b"retained=0", b"retained=1"),
                     self.data.replace(b"004b samples", b"004a samples"), self.data.replace(b"frame=", b"us=")):
            with self.assertRaises(ValueError):
                parse(data, ID)


if __name__ == "__main__":
    unittest.main()
