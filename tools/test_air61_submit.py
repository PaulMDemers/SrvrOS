import unittest

from air61_submit import analyze
from air61_frames import check_vm, compare, drag_costs, gateway_drags


LOG = """desktop-drag-trace: requests=8 ranges=2 stalls=2 dropped=0
desktop-drag-range: first=1 last=4 first_us=1000 last_us=42000
desktop-drag-range: first=6 last=8 first_us=51000 last_us=91000
air61-submit: v1 4 1000 1100 1200 1300 1500 42000 0 0 1600 41800 22000 1000 3 1
air61-submit: v1 8 51000 78000 78100 78200 80000 91000 0 0 80100 90900 0 0 0 0
hsw-phases: v=1 over_20ms=2 dropped=0 invalid=0
hsw-phase: v1 2 20 100 20 22000 20 30
hsw-phase: v1 4 1700 2000 24000 12500 1000 100
hsw-session: latches=9
hsw-desktop: frames=8
"""


class SubmitTests(unittest.TestCase):
    def test_gateway_coverage(self):
        log = """air61-gateway: started=1
air-gateway-period: first_us=10000000 last_us=61950000 peak_gap_us=50000
air-gateway: attempts=1040 replies=1040 span_us=51960000
air61-gateway: exited=1 status=0
desktop-drag-trace: requests=1204 ranges=4 stalls=0 dropped=0
"""
        for i, start in enumerate((1, 12000000, 32000000, 64000000)):
            first = 301*i+1
            log += f"desktop-drag-range: first={first} last={first+300} moves=301 first_us={start} last_us={start+6000000}\n"
            log += f"air61-drag-cost: first={first} wifi=11 changed=0 slow=0 peak_us=20000 samples=300 draw_us=300000 upload_us=400000 present_us=5100000\n"
        self.assertEqual(len(gateway_drags(log)["during"]), 2)
        for old, new in (("replies=1040", "replies=1039"), ("changed=0", "changed=1"),
                         ("wifi=11", "wifi=7"), ("status=0", "status=1"),
                         ("12000000", "8000000"), ("18000000", "14000000"),
                         ("peak_gap_us=50000", "peak_gap_us=1")):
            with self.assertRaises(ValueError):
                gateway_drags(log.replace(old, new))
        with self.assertRaisesRegex(ValueError, "crosses"):
            gateway_drags(log.replace("12000000", "8000000").replace("18000000", "14000000"))

    def test_drag_costs_with_partial_stall_detail(self):
        log = """desktop-drag-trace: requests=300 ranges=1 stalls=299 dropped=43
desktop-drag-range: first=1 last=300 moves=300 first_us=100 last_us=11960100
air61-drag-cost: first=1 wifi=11 changed=0 slow=299 peak_us=40000 samples=299 draw_us=500000 upload_us=200000 present_us=10000000
"""
        report, = drag_costs(log)
        self.assertEqual(report["movement_hz"], 25)
        self.assertEqual(report["before_draw_us"], 1260000)
        for old, new in (("samples=299", "samples=256"), ("slow=299", "slow=298"),
                         ("peak_us=40000", "peak_us=39000"), ("ranges=1", "ranges=2"),
                         ("draw_us=500000", "draw_us=5000000"), ("first=1 wifi", "first=2 wifi")):
            with self.assertRaises(ValueError):
                drag_costs(log.replace(old, new))

    def test_vm_injected_pause(self):
        log = """desktop-drag-trace: requests=3 ranges=1 stalls=1 dropped=0
desktop-drag-range: first=1 last=3 moves=3 first_us=100 last_us=600000
desktop-drag-stall: seq=2 prev_us=100 poll_us=500100 draw_us=500200 upload_us=501000 submit_us=502000 end_us=510000
"""
        self.assertEqual(check_vm(log)["pauses"][0]["pre_poll_us"], 500000)
        for bad in ("poll_us=200", "poll_us=600000"):
            with self.assertRaises(ValueError):
                check_vm(log.replace("poll_us=500100", bad))
        with self.assertRaises(ValueError):
            check_vm(log.replace("dropped=0", "dropped=1"))

    def test_native_regression(self):
        log = """laptop-capture: completed=yes
desktop-drag-trace: requests=2000 ranges=2 stalls=0 dropped=0
desktop-drag-range: first=1 last=1000 moves=1000 first_us=1000 last_us=20001000
desktop-drag-range: first=1001 last=2000 moves=1000 first_us=30001000 last_us=50001000
hsw-phases: v=2 over_20ms=0 dropped=0 invalid=0
hsw-session: latches=2001 late=0
hsw-desktop: frames=2000 clean=1
air61-input-end: ready=1 errors=0 malformed=0 overflows=0
air61-services: pwm_lease=1
air61-services: completed=1 error=0 attempts=41 rejected=0
workspace-home: periodic_attempts=1
workspace-cost: version=3 name=session-a.log start_us=21000000 end_us=21100000
"""
        slow = log.replace("stalls=0", "stalls=1") + LOG.splitlines()[3] + "\n"
        self.assertTrue(compare(log, slow)["gap_rate_increased"])
        self.assertFalse(compare(slow, log)["gap_rate_increased"])
        for bad in (log.replace("late=0", "late=1"), log.replace("21000000", "19000000"),
                    log.replace("50001000", "31001000"), log.replace("clean=1", "clean=0"),
                    log.replace("overflows=0", "overflows=1"), log.replace("rejected=0", "rejected=1")):
            with self.assertRaises(ValueError):
                compare(log, bad)

    def test_nested_and_short_backend(self):
        a, b = analyze(LOG)["stalls"]
        self.assertEqual((a["drag"], b["drag"]), (1, 2))
        self.assertEqual(a["trace_less_wait_us"], 17200)
        self.assertEqual(a["outside_trace_us"], 300)
        self.assertEqual(a["backend"]["outside_us"], 600)
        self.assertEqual(a["backend"]["min_checkpoint_wait_us"], 7800)
        self.assertIsNone(b["backend"])
        self.assertEqual(b["before_submit_us"], 29000)

    def test_peer_identity_and_bounds(self):
        log = LOG.replace("hsw-phases: v=1", "hsw-phases: v=2")
        log = log.replace("hsw-phase: v1", "hsw-phase: v2")
        log = log.replace("22000 20 30", "22000 20 30 0 0 0")
        log = log.replace("12500 1000 100", "12500 1000 100 17 2500 19000")
        log += "worker: us=99000 slot=4 id=17 name=acpi-work state=3\n"
        peer = analyze(log)["stalls"][0]["backend"]["peer"]
        self.assertEqual(peer, dict(identity=17, name="acpi-work", offset_us=2500, turn_us=19000))
        joined = log + """battery-home-waits: fallback=1
battery-backoffs: pending=1 refused=0 retained=1 dropped=0
battery-backoff: v1 1 4000 5200 1
"""
        self.assertEqual(analyze(joined)["stalls"][0]["peer_backoff"]["pending_us"], 1000)
        for bad in ("0 2500 19000", "17 2500 40000", "17 2500 0"):
            with self.assertRaises(ValueError):
                analyze(log.replace("17 2500 19000", bad))

    def test_poll_and_backoff(self):
        log = LOG + """air61-poll-profile: threshold_us=10000
air61-poll: v1 8 2 1 0 2 0 20000 0
battery-home-waits: fallback=2
battery-backoffs: pending=1 refused=1 retained=2 dropped=0
battery-backoff: v1 1 1300 1800 1
battery-backoff: v1 2 77000 78010 0
"""
        a, b = analyze(log)["stalls"]
        self.assertEqual(a["submit_backoff"]["pending_us"], 300)
        self.assertEqual(b["pre_poll_backoff"]["refused_us"], 1000)
        self.assertEqual(b["poll_gap"]["loops"], 2)
        for bad in ("20000 0", "retained=2", "77000 78010", "v1 8 2 1", "pending=1"):
            with self.assertRaises(ValueError):
                analyze(log.replace(bad, "999999"))
        with self.assertRaises(ValueError):
            analyze(log.rsplit("battery-backoff:", 1)[0])

    def test_query_and_delivery(self):
        log = LOG + """battery-batches: retained=2 dropped=0
battery-batch: v1 1 1300 1400 1600 2 1 1 50 90 50 0
battery-batch: v1 2 49000 50000 53000 1 1 0 50 2900 0 1
air61-deliveries: retained=1 dropped=0
air61-delivery: v1 1 49000 78005 77000 77500 52000 77490 15000 3 2 2
"""
        result = analyze(log)
        a, b = result["stalls"]
        self.assertEqual(a["submit_queries"], {1: 100})
        self.assertEqual(b["pre_poll_queries"], {2: 2000})
        self.assertEqual(b["delivery_ids"], [1])
        self.assertEqual(a["delivery_ids"], [])
        for bad, replacement in (("2900", "3100"), ("3 2 2", "1 2 2"),
                                 ("77500", "79000"), ("retained=1", "retained=2"),
                                 ("49000 50000", "51000 50000"), ("dropped=0", "dropped=1")):
            with self.assertRaises(ValueError):
                analyze(log.replace(bad, replacement))

    def test_phase_prefix_only(self):
        partial = LOG.replace("over_20ms=2 dropped=0", "over_20ms=3 dropped=1")
        with self.assertRaises(ValueError):
            analyze(partial)
        report = analyze(partial, allow_phase_prefix=True)
        self.assertEqual((report["phase_dropped"], report["phase_through"]), (1, 4))
        a, b = report["stalls"]
        self.assertTrue(a["phase_covered"])
        self.assertFalse(b["phase_covered"])
        self.assertIsNone(b["backend"])
        self.assertEqual(b["trace_less_wait_us"], 10800)
        for bad in ("invalid=1", "dropped=2"):
            with self.assertRaises(ValueError):
                analyze(partial.replace(bad.split("=")[0]+"=0", bad), allow_phase_prefix=True)

    def test_refuse_incomplete_or_impossible_records(self):
        for old, new in [("stalls=2", "stalls=3"), ("dropped=0", "dropped=1"),
                         ("invalid=0", "invalid=1"), ("latches=9", "latches=8"),
                         ("4 1700", "4 1500"), ("4 1700", "2 1700"),
                         ("22000 1000", "40000 1000"), ("1600 41800", "0 0"),
                         ("first=6", "first=8"), ("over_20ms=2", "over_20ms=3"),
                         ("v1 8", "v2 8"), ("24000", "26000")]:
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                analyze(LOG.replace(old, new))


if __name__ == "__main__":
    unittest.main()
