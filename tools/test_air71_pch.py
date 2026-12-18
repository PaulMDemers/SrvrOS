import subprocess
import tempfile
import unittest
from pathlib import Path

from air71_audio import pch_comparison


class PchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "pch"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-DTEST_PCH",
                            "-Ikernel/include", "-Ishared/include", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            cls.log = subprocess.check_output([exe], text=True).split("case=")[1:]

    def setUp(self):
        self.rows = []
        for n in range(1, 33):
            t = n*10000 - 9000
            self.rows.append(dict(round=n, hint=50, tsc=100, tsc2=100, p2=50, p3=20 if 13<=n<=20 else 0,
                                  p6=0, p7=0, c7_0=90, c7_2=95, rc6=dict(us=[t, t, t+9990, t+9990], burst=[[5, 0]])))
        self.latency = dict(points=[dict(us=[n, n], devices=[dict(bdf=216, power_state=0, bus_master=True)])
                                    for n in (0, 80000, 241000, 321000)])
        self.lines = self.log[0].splitlines()[1:]

    def test_comparison(self):
        result = pch_comparison(self.lines, self.rows, self.latency)
        self.assertEqual(result["inhibited_us"], 80000)
        self.assertEqual([p["percent"]["p3"] for p in result["phases"].values()], [0, 20, 0])

    def test_refusals(self):
        self.assertEqual(len(self.log), 34)
        for case in self.log[1:]:
            with self.assertRaises(ValueError):
                pch_comparison(case.splitlines(), self.rows, self.latency)

    def test_corruption(self):
        for old, new in (("stores=2","stores=1"), ("safe=1","safe=0"), ("n=14","n=15"),
                         ("command=2","command=6"), ("121000,201000","121001,201000"),
                         ("us=81000","us=81001")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                pch_comparison([line.replace(old,new) for line in self.lines], self.rows, self.latency)
        self.latency["points"][-1]["devices"][0]["bus_master"] = False
        with self.assertRaises(ValueError):
            pch_comparison(self.lines, self.rows, self.latency)
