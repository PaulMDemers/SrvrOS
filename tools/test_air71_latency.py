import unittest
from hardware_ap_owner import air71_latency_result


class BoundaryTests(unittest.TestCase):
    def setUp(self):
        self.rows = [dict(rc6=dict(us=[n*10000+500, 0, 0, (n+1)*10000], burst=[[8, 0]]))
                     for n in range(32)]
        self.lines = ["ap-latency: v=1 points=4 fault=0"]
        for n in (0, 8, 24, 32):
            self.lines.extend([
                f"ap-latency: after={n} us={n*10000+10},{n*10000+350} irtl=34882",
                "ap-latency: 24,36,0 216,3,0 224,256,0 225,256,0 226,256,0",
                "ap-latency: 228,256,0 229,256,0 512,256,268636163 768,256,0 1024,256,0",
                "ap-latency: 1280,256,0 1536,0,0 1560,0,0 1568,0,0 1576,0,0",
                "ap-latency: 1584,0,0 1792,256,0"])

    def test_decode(self):
        data = air71_latency_result(self.lines, self.rows)
        self.assertEqual(data["outstanding_ltr"], "unknown")
        point = data["points"][2]
        self.assertEqual(point["irtl"]["limit_ns"], 67584)
        self.assertTrue(point["devices"][0]["pending"])
        self.assertIsNone(point["devices"][1]["pending"])
        self.assertEqual(point["devices"][1]["power_state"], 3)
        self.assertEqual(point["devices"][7]["max_snoop_ns"], 3145728)

    def test_invalid(self):
        for old, new in (("fault=0","fault=1"), ("216,3","216,32"), ("24,36","24,64"),
                         ("225,","224,"), ("268636163","65535"), ("80010","80007"),
                         ("80350","80501"), ("after=24","after=8"), ("irtl=34882","irtl=0")):
            with self.subTest(old=old):
                self.assertIsNone(air71_latency_result([s.replace(old,new) for s in self.lines], self.rows))
        for lines in ([], self.lines[:-1], self.lines*2):
            self.assertIsNone(air71_latency_result(lines, self.rows))
