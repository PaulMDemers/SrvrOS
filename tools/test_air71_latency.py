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

    def failure(self):
        post = [s.replace("ap-latency:", "ap-post:").replace("after=0 us=10,350", "after=2 us=30000,30300")
                .replace("216,3,0", "216,0,0") for s in self.lines[1:6]]
        return ["ap-latency: v=1 points=1 fault=0", *self.lines[1:6],
                "ap-rtc: mode=mwait-c7s edges=2 gap=999940 post=0 restored=1 rounds=1 fault=7",
                "ap-idle: n=1 age=500 us=10000 pass=1", "ap-idle: n=2 age=11000 us=10000 pass=0",
                "ap-timer: v=1 mode=native period=62491 delivered=35 irqs=35 restored=1 pass=0",
                "ap-owner: completed=yes retired=yes memory=retained policy_writes=0",
                "air71-vcs1: original=64 applied=10 persisted=10 restored=64 stores=2 leases=3 wake_writes=9 complete=0",
                "ap-wake: v=1 failed=2 fault=7 release=16000000 safe=1 scanned=1 device=0",
                "ap-peer: id=1 armed=2 done=2 early=0 ack=514 cmd=514 start=80 end=16000100 c3=15900000 c6=0 c7=0",
                "ap-peer: id=2 armed=2 done=2 early=2 ack=513 cmd=258 start=10 end=9122 c3=0 c6=0 c7=0",
                "ap-peer: id=3 armed=2 done=2 early=0 ack=513 cmd=514 start=50 end=16000050 c3=15500000 c6=0 c7=0",
                *post]

    def test_early(self):
        from hardware_ap_owner import air71_wake_trace
        result = air71_wake_trace(self.failure())
        self.assertEqual(result["changed_bdfs"], [216])
        self.assertEqual(result["peers"][1]["ticks"], 9112)
        self.assertTrue(result["peers"][1]["saw_arm"])
        self.assertEqual(result["fault"], 7)

    def test_no_stale_peer(self):
        from hardware_ap_owner import air71_wake_trace
        lines = self.failure()
        lines[-6] = "ap-peer: id=3 armed=1 done=1 early=0 ack=513 cmd=0 start=0 end=0 c3=0 c6=0 c7=0"
        self.assertNotIn("ticks", air71_wake_trace(lines)["peers"][2])
        lines[-6] = lines[-6].replace("cmd=0", "cmd=257")
        self.assertIsNone(air71_wake_trace(lines))

    def test_corrupt_failure(self):
        from hardware_ap_owner import air71_wake_trace
        for old, new in (("id=2","id=1"), ("cmd=258","cmd=514"), ("safe=1","safe=0"),
                         ("us=30000,30300","us=18000,18300"), ("end=9122","end=8"),
                         ("ack=514","ack=515"), ("restored=64","restored=10"),
                         ("after=2 ","after=3 "), ("retired=yes","retired=NO")):
            with self.subTest(old=old):
                self.assertIsNone(air71_wake_trace([s.replace(old,new) for s in self.failure()]))

    def test_scan_skipped_or_failed(self):
        from hardware_ap_owner import air71_wake_trace
        for state in ("safe=0 scanned=0 device=0", "safe=1 scanned=0 device=216"):
            lines = [s.replace("safe=1 scanned=1 device=0", state) for s in self.failure()[:-5]]
            self.assertIsNone(air71_wake_trace(lines)["post"])
        self.assertEqual(air71_wake_trace(["ap-wake: v=1 failed=0 fault=0 release=0 safe=0 scanned=0 device=0"]), dict(failed=0,device=0))

    def test_before_cpu_entry(self):
        from hardware_ap_owner import air71_wake_trace
        lines = [s.replace("fault=7","fault=0").replace("release=16000000","release=0")
                 for s in self.failure() if not s.startswith(("ap-peer:", "ap-idle: n=2 "))]
        for cpu in (1, 2, 3):
            lines.append(f"ap-peer: id={cpu} armed=1 done=1 early=0 ack=513 cmd=0 start=0 end=0 c3=0 c6=0 c7=0")
        self.assertFalse(air71_wake_trace(lines)["attempted"])
