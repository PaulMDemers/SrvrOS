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

    def test_invalid(self):
        for data in (self.data[:-1], self.data * 2, self.data.replace(ID.encode(), b"a"*16),
                     self.data.replace(b"writes=0", b"writes=1"), self.data.replace(b"retained=0", b"retained=1"),
                     self.data.replace(b"004b samples", b"004a samples"), self.data.replace(b"frame=", b"us=")):
            with self.assertRaises(ValueError):
                parse(data, ID)


if __name__ == "__main__":
    unittest.main()
