"""Simulated Air6,2 with the actual display broker and mock desktop."""
import subprocess
import unittest
from air62_map import parse, verify_sessions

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

    def test_wifi_evidence(self):
        from air62_map import WIFI_KEYS
        def receipt(**changes):
            fields = "".join(f" {key}={changes.get(key, 1):016x}" for key in WIFI_KEYS.split())
            return self.data.replace(b"present-v6", b"present-v7").replace(
                b" usb_wait=", fields.encode() + b" usb_wait=")
        self.assertFalse(parse(receipt(), ID, present=True)["review"])
        from air62_map import SAVED_KEYS
        def saved(**changes):
            values = dict(wifi_total_tx=4, wifi_total_rx=6, wifi_leases=2,
                          wifi_gateway_tries=3, wifi_gateway_ok=3)
            values.update(changes)
            fields = "".join(f" {k}={values.get(k, 0):016x}" for k in SAVED_KEYS.split())
            return receipt(wifi_tx=0).replace(b"present-v7", b"present-v8").replace(
                b" usb_wait=", fields.encode() + b" usb_wait=")
        self.assertFalse(parse(saved(), ID, present=True)["review"])
        self.assertTrue(parse(saved(wifi_total_tx=0), ID, present=True)["review"])
        for key in ("wifi_manual_ok", "wifi_auto_connected", "wifi_gateway_ok"):
            with self.assertRaises(ValueError):
                parse(saved(**{key: 7}), ID, present=True)
        for key in ("wifi_rx", "wifi_tx", "wifi_closed", "wifi_retired", "wifi_removed"):
            self.assertTrue(parse(receipt(**{key: 0}), ID, present=True)["review"])
        for key, value in (("wifi_dhcp", 0), ("wifi_rows", 25), ("wifi_start", 2)):
            with self.assertRaises(ValueError):
                parse(receipt(**{key: value}), ID, present=True)

    def test_latency(self):
        report = parse(self.data, ID, present=True, require_latency=True)
        for mode in ("free", "drag"):
            p = report["pointer"][mode]
            self.assertEqual(p["samples"], 3)
            self.assertGreaterEqual(p["mean_us"]["queue"], 20)
            self.assertGreaterEqual(p["mean_us"]["compose"], 50)
            self.assertGreater(p["mean_us"]["latch"], 0)
        self.assertGreater(report["pointer"]["free"]["oldest_mean_us"],
                           report["pointer"]["free"]["newest_mean_us"])
        for mode, unmatched in (("stale", 6), ("wheel", 0)):
            skipped = parse(run(mode), ID, present=True, require_latency=True)
            self.assertTrue(skipped["review"])
            self.assertEqual(skipped["pointer"], {})
            self.assertEqual(skipped["mapping"]["unmatched"], unmatched)
        header, body = self.data.split(b"\n", 1)
        v5 = header.split(b" boot=")[0].replace(b"present-v6", b"present-v5")+b" usb_wait="+self.data.split(b" usb_wait=")[1]
        parse(v5, ID, present=True, require_service=True)
        header = v5.split(b"\n")[0]
        v4 = header.split(b" max_progress_us=")[0].replace(b"present-v5", b"present-v4")+b" usb_wait="+self.data.split(b" usb_wait=")[1]
        parse(v4, ID, present=True, require_service=True)
        prefix = header.split(b" session=")[0].replace(b"present-v5", b"present-v3")
        v3 = prefix+b" usb_wait="+self.data.split(b" usb_wait=")[1]
        parse(v3, ID, present=True, require_service=True)
        prior = prefix.replace(b"present-v3", b"present-v2")+b" unmatched="+self.data.split(b" unmatched=")[1]
        parse(prior, ID, present=True, require_latency=True)
        with self.assertRaises(ValueError):
            parse(prior, ID, present=True, require_service=True)
        old = prefix.replace(b"present-v3", b"present-v1")+b"\n"+body
        self.assertNotIn("pointer", parse(old, ID, present=True))
        with self.assertRaises(ValueError):
            parse(old, ID, present=True, require_latency=True)

    def test_daily(self):
        m = parse(self.data, ID, present=True)["mapping"]
        self.assertTrue(all(m[k]==1 for k in "boot battery ac fan cpu audio keyboard panel".split()))
        report = parse(run("stale-power"), ID, present=True)
        self.assertEqual(report["mapping"]["ac"], 0)
        self.assertIn("unavailable battery", report["review"])
        self.assertEqual(parse(run("repeat-boot"), ID, present=True)["mapping"]["boot"], 2)
        with self.assertRaises(ValueError):
            parse(self.data.replace(b" battery=0000000000000001", b" battery=0000000000000000"), ID, present=True)

    def test_sustained(self):
        for mode, frames in (("renew", 6), ("sustain", 4102)):
            raw = run(mode)
            m = parse(raw, ID, present=True, require_service=True)["mapping"]
            self.assertEqual(m["draws"], frames)
            # A late third frame must survive reuse of its trace slot.
            self.assertEqual(m["late"], int(mode == "sustain"))
            self.assertEqual(m["final"] - m["initial"], frames + 1)
            self.assertGreater(m["elapsed"], 55000000)
            self.assertLessEqual(m["max_progress_us"], 55000000)
            self.assertEqual(m["restored"], 2712)
            start = raw.index(b" max_progress_us=")+len(b" max_progress_us=")
            for bad in (0, 55000001):
                with self.assertRaises(ValueError):
                    parse(raw[:start]+f"{bad:016x}".encode()+raw[start+16:], ID, present=True)
        self.assertEqual(run("stalled"), b"")

    def test_reopen(self):
        data = run("again").split(b"end\n")
        self.assertEqual(len(data), 4)
        reports = [parse(row+b"end\n", ID, present=True, require_service=True) for row in data[:-1]]
        verify_sessions(reports)
        self.assertEqual([r["mapping"]["park"] for r in reports], [1, 0, 0])
        self.assertEqual([r["mapping"]["ram_home"] for r in reports], [0, 0, 1])
        self.assertTrue(all(not r["review"] for r in reports))
        for rows in (reports[:1], reports[::-1], [reports[0]]*2):
            with self.assertRaises(ValueError):
                verify_sessions(rows)
        for key in ("boot", "epoch", "initial", "pin", "asls"):
            m = reports[1]["mapping"]
            value = m[key]
            m[key] = 0
            with self.assertRaises(ValueError):
                verify_sessions(reports)
            m[key] = value

    def test_reopen_refusal(self):
        for mode in ("owner", "guard", "counter", "engine", "leak", "cache", "init", "drain"):
            with self.subTest(mode=mode):
                run("again-"+mode)

    def test_service(self):
        m = parse(self.data, ID, present=True, require_service=True)["mapping"]
        self.assertTrue(0 < m["usb_wait"] <= 32*m["draws"])
        self.assertEqual(m["usb_rearmed"], 6)
        for key in ("usb_wait", "usb_blocked", "usb_pairs", "usb_during_wait", "usb_served", "usb_max"):
            start = self.data.index(b" "+key.encode()+b"=")+len(key)+2
            with self.subTest(key=key), self.assertRaises(ValueError):
                parse(self.data[:start]+b"ffffffffffffffff"+self.data[start+16:], ID, present=True)
        missing = self.data.replace(b"usb_rearmed=0000000000000006", b"usb_rearmed=0000000000000000")
        self.assertTrue(parse(missing, ID, present=True)["review"])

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
                    "reservations", "pin", "retired", "checks", "clean", "surface", "partial", "tiles",
                    "unmatched", "free_count", "drag_peak", "free_pack", "drag_over33", "drag_oldest"):
            start = self.data.index(b" "+key.encode()+b"=")+len(key)+2
            with self.subTest(key=key), self.assertRaises(ValueError):
                parse(self.data[:start]+b"ffffffffffffffff"+self.data[start+16:], ID, present=True)


if __name__ == "__main__":
    unittest.main()
