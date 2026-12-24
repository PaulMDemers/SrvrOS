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


class ConstraintTests(unittest.TestCase):
    def test_transfer_faults(self):
        from pathlib import Path
        import subprocess
        import tempfile
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "transfer"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "tools/test_air71_well_transfer.c", "-o", exe], cwd=root, check=True)
            subprocess.run([exe], check=True)


    def test_air71_well_pulse(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import hdmi_widgets_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "widgets"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-Ishared/include", "-DSRVROS_AIR71_WPULSE", "-DSRVROS_AIR71_HRESET", "-DSRVROS_AIR71_HWAKE", "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "-DTEST_AIR71_VENDOR", "-DSRVROS_AIR71_VENDOR", "-DSRVROS_AIR71_WIDGET",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe], cwd=root, check=True)
            logs = [subprocess.check_output([exe, str(n)]) for n in range(119)]
        names = ("boot.log", "exit.log")
        def parse(a, b):
            return hdmi_widgets_result(dict(zip(names, (a, b))), hreset=True, hmark=True,
                                       h04=True, hprof=True, joined=True, wpulse=True)
        for n, log in enumerate(logs):
            if n in (0, 20, 27):
                pulse = parse(log, log)["well_pulse"]
                self.assertEqual(pulse["c3"], 123)
                self.assertFalse(pulse["coordinated"])
                self.assertTrue(pulse["off_verified"] and pulse["restored"])
            else:
                with self.assertRaises(ValueError):
                    parse(log, log)
        good = logs[0]
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, good), hreset=True, hmark=True,
                                h04=True, hprof=True, joined=True)
        for a, b in [(b"air71-wpulse:", b"x:"), (b"frames=800,802", b"frames=800,800"),
                     (b"2,0,2", b"2,2,2"), (b"off=1 on=1", b"off=0 on=1"),
                     (b"down_us=", b"down_us=1000"), (b"up_us=", b"up_us=1000"),
                     (b"c3=123", b"c3=900000"), (b"maps=7 retired=7", b"maps=7 retired=6"),
                     (b"reserve=", b"reserve=9"), (b"low=1634", b"low=1500")]:
            bad = good.replace(a, b)
            self.assertNotEqual(good, bad)
            with self.assertRaises(ValueError):
                parse(bad, bad)
            with self.assertRaises(ValueError):
                parse(good, bad)

    def test_hdmi_reset(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import hdmi_widgets_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "widgets"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-Ishared/include", "-DSRVROS_AIR71_HRESET", "-DSRVROS_AIR71_HWAKE", "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "-DTEST_AIR71_VENDOR", "-DSRVROS_AIR71_VENDOR", "-DSRVROS_AIR71_WIDGET",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe], cwd=root, check=True)
            logs = [subprocess.check_output([exe, str(n)]) for n in range(107)]
        names = ("boot.log", "exit.log")
        for n, log in enumerate(logs):
            if n in (0, 20, 27):
                result = hdmi_widgets_result(dict.fromkeys(names, log), hreset=True, hmark=True, h04=True, hprof=True, joined=True)
                self.assertTrue(result["reset_tested"] and result["presence_retained"])
                self.assertEqual(len(result["passes"]), 4)
                self.assertEqual(result["gets"], 115)
                self.assertEqual(result["owner_checkpoints"], 13)
                self.assertEqual(result["profile"]["paired"], 226)
                self.assertEqual(result["profile"]["joined"], 104)
                self.assertLess(result["profile"]["returned_us"], 100000)
                self.assertEqual(len(result["preparation"]["elapsed_us"]), 21)
                self.assertLess(result["preparation"]["gate_us"], 45000)
            else:
                with self.assertRaises(ValueError):
                    hdmi_widgets_result(dict.fromkeys(names, log), hreset=True, hmark=True, h04=True, hprof=True, joined=True)
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, logs[0]), hwake=True)
        timed = b"".join(line for line in logs[0].splitlines(True) if not line.startswith(b"air71-hprof:"))
        self.assertTrue(hdmi_widgets_result(dict.fromkeys(names, timed), hreset=True, hmark=True, h04=True)["reset_tested"])
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, timed), hreset=True, hmark=True, h04=True, hprof=True, joined=True)
        marked = b"".join(line for line in timed.splitlines(True) if not line.startswith(b"air71-h04:"))
        self.assertTrue(hdmi_widgets_result(dict.fromkeys(names, marked), hreset=True, hmark=True)["reset_tested"])
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, marked), hreset=True, hmark=True, h04=True, hprof=True, joined=True)
        legacy = dict.fromkeys(names, marked.replace(b"air71-hmark: v=1 steps=13\n", b""))
        self.assertTrue(hdmi_widgets_result(legacy, hreset=True)["reset_tested"])
        with self.assertRaises(ValueError):
            hdmi_widgets_result(legacy, hreset=True, hmark=True, h04=True, hprof=True, joined=True)
        prior = dict.fromkeys(names, logs[0].replace(b" joined=104", b""))
        self.assertTrue(hdmi_widgets_result(prior, hreset=True, hmark=True, h04=True, hprof=True)["reset_tested"])
        with self.assertRaises(ValueError):
            hdmi_widgets_result(prior, hreset=True, hmark=True, h04=True, hprof=True, joined=True)
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, logs[0]), hreset=True, hmark=True, h04=True, hprof=True)
        for old, new in [(b"pairs=226", b"pairs=225"), (b"reserve=", b"reserve=1"),
                         (b"joined=104", b"joined=103"),
                         (b"admit=", b"admit=9"), (b"recovered=", b"recovered=8"),
                         (b"returned=", b"returned=1"), (b"guard_us=", b"guard_us=9"),
                         (b"air71-h04: n=2 ", b"air71-h04: n=3 "),
                         (b"gate_us=", b"gate_us=45000"), (b"paint_us=", b"paint_us=9999"),
                         (b"air71-h04: n=1 elapsed_us=", b"air71-h04: n=1 elapsed_us=9"),
                         (b"steps=13", b"steps=12"), (b"edges=2", b"edges=3"), (b"presence=1", b"presence=0"),
                         (b"low=1105", b"low=1099"), (b"settle=2005", b"settle=10000"),
                         (b"first_cmd=0", b"first_cmd=1"), (b"icis_ack=116", b"icis_ack=117"),
                         (b"retired=6", b"retired=5"), (b"state=1 wake=0", b"state=0 wake=0"),
                         (b"i=78 cmd=4130560 value=64", b"i=78 cmd=4130560 value=0")]:
            bad = logs[0].replace(old, new)
            self.assertNotEqual(bad, logs[0])
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict.fromkeys(names, bad), hreset=True, hmark=True, h04=True, hprof=True, joined=True)
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict(zip(names, (bad, logs[0]))), hreset=True, hmark=True, h04=True, hprof=True, joined=True)

    def test_hdmi_wake(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import hdmi_widgets_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "widgets"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DSRVROS_AIR71_HWAKE", "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "-DTEST_AIR71_VENDOR", "-DSRVROS_AIR71_VENDOR", "-DSRVROS_AIR71_WIDGET",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe], cwd=root, check=True)
            logs = [subprocess.check_output([exe, str(n)]) for n in range(25)]
        names = ("boot.log", "exit.log")
        for n, log in enumerate(logs):
            if n in (0, 20):
                result = hdmi_widgets_result(dict.fromkeys(names, log), hwake=True)
                self.assertEqual(result["state_immediate"], int(n == 20))
                self.assertEqual(result["gets"], 59)
                self.assertTrue(result["wake_acknowledged"])
            else:
                with self.assertRaises(ValueError):
                    hdmi_widgets_result(dict.fromkeys(names, log), hwake=True)
        with self.assertRaises(ValueError):
            hdmi_widgets_result(dict.fromkeys(names, logs[0]))
        for old, new in [(b"ack=1 immediate", b"ack=2 immediate"), (b"tag=62", b"tag=63"),
                         (b"reasserted=0", b"reasserted=1"), (b"value=64", b"value=65"),
                         (b"us=4023", b"us=3999"), (b"reads=59", b"reads=60")]:
            bad = logs[0].replace(old, new)
            self.assertNotEqual(bad, logs[0])
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict.fromkeys(names, bad), hwake=True)
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict(zip(names, (bad, logs[0]))), hwake=True)

    def test_hdmi_widgets(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import hdmi_widgets_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "widgets"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "-DTEST_AIR71_VENDOR", "-DSRVROS_AIR71_VENDOR", "-DSRVROS_AIR71_WIDGET",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe], cwd=root, check=True)
            logs = [subprocess.check_output([exe, str(n)]) for n in range(25)]
        names = ("boot.log", "exit.log")
        result = hdmi_widgets_result(dict.fromkeys(names, logs[0]))
        self.assertTrue(result["stable"])
        self.assertEqual(result["gets"], 56)
        for case, pin_id in ((0, 3), (14, 2)):
            captured = hdmi_widgets_result(dict.fromkeys(names, logs[case]))
            for scan in captured["passes"]:
                nodes = scan["widgets"]
                self.assertEqual(set(nodes), {1, 2, 3})
                pin = nodes[pin_id]
                self.assertEqual(pin["role"], "pin")
                self.assertTrue(pin["enabled"])
                self.assertEqual((pin["tag"], pin["control"], pin["actual"]), (3, 0, 0))
                self.assertEqual(pin["first_list"], 5-pin_id)
                self.assertEqual(nodes[5-pin_id]["role"], "converter")
                self.assertNotIn("control", nodes[5-pin_id])
        minimal = hdmi_widgets_result(dict.fromkeys(names, logs[23]))
        self.assertEqual(minimal["gets"], 34)
        for field in ("power", "enabled", "amp", "sense", "connections"):
            self.assertNotIn(field, minimal["passes"][0]["widgets"][3])
        self.assertFalse(hdmi_widgets_result(dict.fromkeys(names, logs[15]))["stable"])
        for i, log in enumerate(logs):
            if i not in (0, 14, 15, 23):
                with self.assertRaises(ValueError):
                    hdmi_widgets_result(dict.fromkeys(names, log))
        for a, b in [(b"cmd=983040", b"cmd=8880384"), (b"ack=56", b"ack=55"),
                     (b"value=131074", b"value=131079"), (b"cmd=3080201", b"cmd=5177353"),
                     (b"max_us=1 ", b"max_us=5000 "), (b"i=5 ", b"i=4 "),
                     (b"value=2156275720", b"value=0"), (b"set=0 restored", b"set=1 restored")]:
            self.assertIn(a, logs[0])
            bad = logs[0].replace(a, b)
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict.fromkeys(names, bad))
            with self.assertRaises(ValueError):
                hdmi_widgets_result(dict(zip(names, (logs[0], bad))))

    def test_display_vendor(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import display_vendor_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "hdmi"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "-DTEST_AIR71_VENDOR", "-DSRVROS_AIR71_VENDOR",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe], cwd=root, check=True)
            good = subprocess.check_output([exe, "0"])
            for fault in range(1, 12):
                self.assertNotIn(b"air71-hdmi: v=1", subprocess.check_output([exe, str(fault)]))
        pair = dict.fromkeys(("boot.log", "exit.log"), good)
        result = display_vendor_result(pair)
        self.assertEqual(result["other_bits"], 128)
        self.assertTrue(result["extra_pins_converters"] and result["dp12_features"])
        for old, new in [(b"get=9404672", b"get=8880384"), (b"pci=6,2,6", b"pci=6,2,2"),
                         (b"us=1 valid", b"us=5000 valid"), (b"response=131", b"response=4294967295"),
                         (b"command=8880384", b"command=0"), (b"retired=5", b"retired=4"),
                         (b"ack=1 get", b"ack=2 get"), (b"set=0 restored", b"set=1 restored")]:
            self.assertIn(old, good)
            bad = good.replace(old, new)
            with self.assertRaises(ValueError):
                display_vendor_result(dict.fromkeys(pair, bad))
            with self.assertRaises(ValueError):
                display_vendor_result(dict(pair, **{"boot.log": bad}))

    def test_panel_and_links(self):
        from pathlib import Path
        import subprocess
        import tempfile
        from air71_constraints import constraints_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "panel"
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "tools/test_air71_display_power.c", "-o", exe], cwd=root, check=True)
            panel = subprocess.check_output([exe])
            subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DSRVROS_AIR71_TRANSFER", "-DSRVROS_AIR71_HDA_OWNER", "-Ikernel/include",
                            "tools/test_air71_display_power.c", "kernel/src/drivers/intel_display_hda.c",
                            "kernel/src/drivers/intel_hda_owner.c", "-o", exe],
                           cwd=root, check=True)
            transfer = subprocess.check_output([exe])
        addresses = [24, 216, 224, 225, 226, 228, 229, 512, 768, 1024, 1280,
                     1536, 1560, 1568, 1576, 1584, 1792]
        buses = [1, 2, 3, 5, 4, 0, 0, 0, 6, 7, 8, 57, 106, 107, 0]
        devices = [dict(bdf=bdf, raw=268636163, aspm=0 if bdf in (228, 1280) else 2) for bdf in addresses]
        points = []
        rows = []
        for n in (0, 8, 24, 32):
            points.append(dict(after=n, us=[n*10000, n*10000+400], devices=devices))
            rows.append(f"air71-pipe: after={n} frame={n} plane=2550137856")
            for device, bus in zip(devices[2:], buses):
                bdf = device["bdf"]
                route = bus*65792 + (bdf >> 8) if bus else 0
                link = (0x3012 << 16) | device["aspm"]
                rows.append(f"air71-pcie: bdf={bdf} dev=1024 cap=36846610 link={link} buses={route}")
        log = ("\n".join(rows)+"\n").encode() + panel

        def check(a, b):
            return constraints_result({"boot.log": a, "exit.log": b}, dict(points=points))

        from air71_constraints import transfer_result, marker_result
        paired = dict.fromkeys(("boot.log", "exit.log"), transfer)
        from air71_constraints import gate_audio_result
        from air71_constraints import display_reply_result
        reply = display_reply_result(paired)
        self.assertEqual((reply["root_query"], reply["pairs"]), ("revision_id", 16))
        self.assertTrue(reply["matches_reference"])
        self.assertFalse(reply["reset_tested"] or reply["recovery_verified"])
        for before, after in [(b"command=983042", b"command=0"),
                              (b"response=1048576", b"response=1")]:
            other = transfer.replace(before, after)
            self.assertFalse(display_reply_result(dict.fromkeys(paired, other))["matches_reference"])
            with self.assertRaises(ValueError):
                display_reply_result(dict.fromkeys(paired, transfer.replace(before, after, 1)))
        for bad in (transfer.replace(b"icis=2", b"icis=3"), transfer.replace(b"reads=4", b"reads=2"),
                    transfer.replace(b"ack=0 reset=0", b"ack=1 reset=0"),
                    transfer.replace(b"display-reply: n=1", b"display-reply: n=0"),
                    transfer.replace(b"sizes=0,0", b"sizes=0,255"),
                    transfer.replace(b"response=1048576", b"response=4294967295")):
            with self.assertRaises(ValueError):
                display_reply_result(dict.fromkeys(paired, bad))
            with self.assertRaises(ValueError):
                display_reply_result(dict(paired, **{"exit.log": bad}))
        gate = gate_audio_result(paired)
        self.assertEqual(gate["status"]["state"], 1)
        self.assertFalse(gate["power_down_tested"])
        for bad in (transfer.replace(b"state=1 ", b"state=0 ", 1),
                    transfer.replace(b"wake=0", b"wake=65535"),
                    transfer.replace(b"off=0", b"off=1"),
                    transfer.replace(b"retired=1", b"retired=0"),
                    transfer.replace(b"gate-hda: n=2", b"gate-hda: n=3")):
            with self.assertRaises(ValueError):
                gate_audio_result(dict.fromkeys(paired, bad))
            with self.assertRaises(ValueError):
                gate_audio_result(dict(paired, **{"exit.log": bad}))
        self.assertEqual(len(marker_result(paired)["checkpoints"]), 7)
        for before, after in [(b"writes=0 verified", b"writes=1 verified"), (b"step=2", b"step=1"),
                              (b"painted=1", b"painted=0"), (b"step=6", b"missing"),
                              (b"end=6020005", b"end=6000000")]:
            self.assertIn(before, transfer)
            bad = transfer.replace(before, after)
            with self.assertRaises(ValueError):
                marker_result(dict.fromkeys(paired, bad))
            with self.assertRaises(ValueError):
                marker_result(dict(paired, **{"exit.log": bad}))
        new = log[:-len(panel)] + transfer
        baseline = check(new, new)
        self.assertTrue(transfer_result({"boot.log": new, "exit.log": new}, baseline)["restored"])
        for bad in (log, new+transfer, new.replace(b"writes=4", b"writes=3"),
                    new.replace(b"1,3,2,3,1", b"1,3,2,0,1"), new.replace(b"restored=1", b"restored=0")):
            with self.assertRaises(ValueError):
                transfer_result({"boot.log": new, "exit.log": bad}, baseline)
        result = check(log, log)
        links = result["boundaries"][1]["links"]
        self.assertFalse(links["thunderbolt"]["l1_enabled"])
        self.assertTrue(links["wifi"]["l1_enabled"])
        self.assertEqual(result["post_handback"][0]["enabled"], [True, False, False])
        self.assertFalse(result["post_handback"][0]["psr_enabled"])
        cfg = result["post_handback"][0]["watermark_config"]
        self.assertEqual(cfg["wm0"][0], dict(primary=18, sprite=3, cursor=4))
        self.assertEqual(cfg["wm0"][2]["primary"], 2)
        self.assertTrue(cfg["partition_5_6"] and cfg["well_requests"]["bios"])
        self.assertEqual(cfg["lp_sprite"], [12, 13, 14])
        deps = result["post_handback"][0]["dependencies"]
        self.assertTrue(result["dependencies_stable"] and deps["irq_quiet"] and deps["vga_disabled"])
        self.assertEqual(deps["enabled_ports"], ["A"])
        busy = log.replace(b"n=1 b=0,4294967295,0,0", b"n=1 b=0,4294967295,1,0")
        self.assertFalse(check(busy, busy)["dependencies_stable"])
        self.assertFalse(check(busy, busy)["post_handback"][1]["dependencies"]["irq_quiet"])
        prior = b"\n".join(s for s in log.splitlines() if not s.startswith(b"air71-well")).replace(b"retired=6", b"retired=3")
        self.assertNotIn("dependencies", check(prior, prior)["post_handback"][0])
        with self.assertRaises(ValueError):
            constraints_result(dict.fromkeys(["boot.log", "exit.log"], prior), dict(points=points), True, True)
        legacy = b"\n".join(s for s in prior.splitlines() if not s.startswith(b"air71-wm:"))
        self.assertNotIn("watermark_config", check(legacy, legacy)["post_handback"][0])
        with self.assertRaises(ValueError):
            constraints_result(dict.fromkeys(["boot.log", "exit.log"], legacy), dict(points=points), True)
        for old, new in [(b"wm: n=1", b"wm: n=0"), (b"wm: n=1 wm0=1180420", b"wm: n=1 wm0=0"),
                         (b"misc=1", b"misc=4294967295"), (b"after=24", b"after=8"), (b"bdf=512", b"bdf=768"),
                         (b"buses=131584", b"buses=65792"), (b"retired=6", b"retired=2"),
                         (b"writes=0", b"writes=1"), (b"4294967295", b"4294967296"),
                         (b"b=0,", b"b=4294967295,"), (b"irq: n=1", b"irq: n=0"),
                         (b"cap=36846610", b"cap=4294967295"), (b"us=20002", b"us=19999")]:
            bad = log.replace(old, new)
            with self.assertRaises(ValueError):
                check(bad, log)
            with self.assertRaises(ValueError):
                check(bad, bad)
