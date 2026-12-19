import unittest
from hardware_air71_platform import platform_result


class Air71PlatformTests(unittest.TestCase):
    def setUp(self):
        self.package = dict(status="PASS", snapshot_us=[10, 2010], devices=[])
        self.text = "air71-platform: v=1 fault=0 points=3 links=1 writes=0 forcewake=0 completed=yes\n"
        self.text += "cpu-load-power: power_state=2 sample_us=1000 flags=1\n"
        for bdf, identity in [(0,0x16048086),(16,0x16268086),(248,0x9cc38086),(512,0x157014e4)]:
            dev = dict(bdf=bdf, start=dict(id=identity, flags=6 if bdf==512 else 0),
                       decoded_start=dict(ltr_enabled=True), decoded_end=dict(ltr_enabled=True))
            self.package["devices"].append(dev)
            if bdf==512:
                self.text += "air71-ltr: bdf=512 state=1,1 offset=432,432 raw=268636163,268636163\n"
            else:
                self.text += f"air71-ltr: bdf={bdf} state=2,2 offset=0,0 raw=0,0\n"
        for i, tick in enumerate([4294967294, 2, 4]):
            t=20+1000*i
            self.text += f"air71-rc6: i={i} sample={1000 if i==1 else 0} us={t},{t+1} status=0 rc6={tick}\n"
            self.text += f"air71-limit: i={i} bdf=512 raw=268636163\n"

    def test_wrap_and_change(self):
        r = platform_result(self.text, self.package)
        self.assertEqual(r["rc6_nominal_ns"], 6*1280)
        self.assertTrue(r["within_clock_bounds"])
        self.assertFalse(r["latency"]["512"]["changed"])
        self.assertEqual(r["latency"]["512"]["decoded"]["268636163"]["snoop_ns"],3145728)
        r = platform_result(self.text.replace("raw=268636163\n","raw=0\n",1),self.package)
        self.assertTrue(r["latency"]["512"]["changed"])

    def test_clock_disagreement(self):
        r = platform_result(self.text.replace("rc6=2\n","rc6=2000\n"), self.package)
        self.assertFalse(r["within_clock_bounds"])
        self.assertIsNone(r["rc6_basis_points"])

    def test_rejection(self):
        for a,b in [("writes=0","writes=1"),("fault=0","fault=1"),("forcewake=0","forcewake=1"),
                    ("points=3","points=2"),("links=1","links=0"),("us=1020","us=999"),
                    ("rc6=2\n","rc6=4294967295\n"),("offset=432,432","offset=433,433"),
                    ("sample=1000","sample=1001"),("bdf=248","bdf=16"),("state=1,1","state=1,2"),
                    ("i=2 bdf=512","i=1 bdf=512"),("i=1 bdf=512","i=1 bdf=513")]:
            with self.subTest(a=a):
                self.assertIsNone(platform_result(self.text.replace(a,b,1),self.package))
        self.assertIsNone(platform_result(self.text+self.text,self.package))
        self.assertIsNone(platform_result(self.text,None))
