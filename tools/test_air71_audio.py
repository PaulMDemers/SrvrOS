import re
import subprocess
import tempfile
import unittest
from pathlib import Path

from air71_audio import audio_result, pch_samples


class AudioTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "audio"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            log = subprocess.check_output([exe], text=True)
        cls.cases = re.split(r"mode=[0-9]+\n", log)[1:]

    def test_clean(self):
        result = pch_samples(self.cases[0].splitlines())
        self.assertTrue(result["stable"])
        self.assertTrue(result["bus_master"])
        self.assertFalse(result["samples"][0]["dma_enabled"])
        self.assertFalse(result["d3_authorized"])

    def test_refusals(self):
        for n in (1, 2, 3, 4, 5, 6, 7, 11):
            data = dict.fromkeys(("boot.log", "exit.log"), self.cases[n].encode())
            self.assertFalse(audio_result(data)["complete"])
        self.assertEqual(self.cases[8], "")  # failed unmap must halt

    def test_controls(self):
        reset = pch_samples(self.cases[9].splitlines())
        self.assertIsNone(reset["samples"][1]["dma_enabled"])
        running = pch_samples(self.cases[10].splitlines())
        self.assertTrue(running["samples"][1]["dma_enabled"])
        self.assertFalse(running["d3_authorized"])

    def test_corruption(self):
        for a, b in (("run=0", "run=256"), ("streams=8", "streams=7"),
                     ("9001000", "9000010"), ("ctrl=1", "ctrl=0"),
                     ("retired=1", "retired=0"), ("n=1", "n=0")):
            with self.subTest(a=a), self.assertRaises(ValueError):
                pch_samples(self.cases[0].replace(a, b).splitlines())
        with self.assertRaises(ValueError):
            audio_result({"boot.log": self.cases[0].encode(), "exit.log": b""})
        with self.assertRaises(ValueError):
            audio_result(dict.fromkeys(("boot.log", "exit.log"), self.cases[0].encode()))
