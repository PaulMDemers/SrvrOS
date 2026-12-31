import unittest

from air72_power import verify_kernel_return, verify_wake_receipt, wake_observation, verify_entry_start, AIR_STEPS, verify_air_plan, compare, verify_home, verify_sleep, verify_s3_inventory


class ConnectedPower(unittest.TestCase):
    def test_pci_signal_detail(self):
        legacy = wake_observation(47, 2, 1)
        self.assertEqual(legacy["meaning"], "controller reset or root repair failed")
        self.assertEqual(wake_observation(47, 2, 1, 2, 1), dict(legacy, repeat_confirmed=True))
        self.assertEqual(wake_observation(47, 2, 1, pci_detail=True), dict(legacy, detail=None))
        self.assertFalse(legacy["repeat_confirmed"])
        expected = {
            11: "reset refused", 12: "legacy capability", 13: "BIOS", 14: "SMI",
            22: "bus plan", 23: "active bridge", 24: "withdrawal", 31: "endpoint",
            32: "bridge I/O", 33: "prefetch", 34: "root image", 41: "timed out",
            42: "post-reset", 43: "bindings", 44: "new decode",
        }
        for code, reason in expected.items():
            pair = divmod(code, 10)
            groups = (2, 1, *pair)
            once = wake_observation(47, *groups, pci_detail=True)
            self.assertEqual(wake_observation(47, *groups, pci_detail=1), once)
            if code != 41:
                self.assertEqual(wake_observation(47, *groups, pci_detail=2), once)
                self.assertEqual(wake_observation(47, *groups, pci_detail=3), once)
            self.assertEqual((once["short"], once["detail"], once["repeat_confirmed"]), (groups, pair, False))
            self.assertIn(reason, once["meaning"])
            self.assertEqual(wake_observation(47, *groups, *groups, pci_detail=True),
                             dict(once, repeat_confirmed=True))
            with self.assertRaises(ValueError):
                wake_observation(47, *groups)
            self.assertEqual(wake_observation(47, *pair, *pair, pci_detail=True),
                             wake_observation(47, *pair, *pair))
        for tail in ((1,), (2, 1), (0, 1), (1, 5), (4, 4, 2), (4, 4, 4, 4),
                     (4, 4, 2, 1, 4, 3), (4, 4, 2, 2, 4, 4), (4, 4, 2, 1, 4, 4, 1)):
            with self.assertRaises(ValueError):
                wake_observation(47, 2, 1, *tail, pci_detail=True)
        with self.assertRaises(ValueError):
            wake_observation(46, 2, 1, 4, 4, pci_detail=True)

    def test_xhci_reset_signal_detail(self):
        self.assertEqual(wake_observation(47, 2, 1, pci_detail=2),
                         wake_observation(47, 2, 1, pci_detail=True))
        for code, reason in ((41, "HCRST still set at the poll limit"), (51, "initial 1 ms quiet delay"),
                             (52, "10 ms polling delay"), (53, "USBCMD read returned all ones"),
                             (54, "unexpected nonzero value")):
            groups = (2, 1, *divmod(code, 10))
            once = wake_observation(47, *groups, pci_detail=2)
            self.assertIn(reason, once["meaning"])
            self.assertFalse(once["repeat_confirmed"])
            self.assertEqual(wake_observation(47, *groups, *groups, pci_detail=2),
                             dict(once, repeat_confirmed=True))
            if code == 41:
                self.assertIn("100 × 10 ms", once["meaning"])
                self.assertIn("1000 × 10 ms", once["meaning"])
            else:
                self.assertEqual(wake_observation(47, *groups, pci_detail=3), once)
                for version in (False, True, 1):
                    with self.assertRaises(ValueError):
                        wake_observation(47, *groups, pci_detail=version)
        for counts in ((5, 1), (2, 5), (2, 1, 5), (2, 1, 5, 0), (2, 1, 5, 5),
                       (2, 1, 4, 5), (2, 1, 6, 1), (2, 1, 2, 1), (2, 1, 5, 1, 5, 1),
                       (2, 1, 5, 1, 2, 1, 5, 2), (2, 1, 4, 1, 2, 1, 5, 1)):
            with self.assertRaises(ValueError):
                wake_observation(47, *counts, pci_detail=2)
        for revision, version in ((46, 2), (46, 3), (46, 4), (47, 5), (47, "2"), (47, -1)):
            with self.assertRaises(ValueError):
                wake_observation(revision, 2, 1, 4, 1, pci_detail=version)

    def test_pre_reset_signal_detail(self):
        self.assertEqual(wake_observation(47, 2, 1, pci_detail=3),
                         wake_observation(47, 2, 1, pci_detail=2))
        for code, reason in ((41, "stable matching"), (61, "CLK2 or AX15"), (62, "SWAI or SAIP"),
                             (63, "port 14 link fields"), (64, "missing or unstable")):
            groups = (2, 1, *divmod(code, 10))
            once = wake_observation(47, *groups, pci_detail=3)
            self.assertIn(reason, once["meaning"])
            self.assertEqual(once["short"], groups)
            self.assertFalse(once["repeat_confirmed"])
            self.assertEqual(wake_observation(47, *groups, *groups, pci_detail=3),
                             dict(once, repeat_confirmed=True))
            if code != 41:
                for version in (False, 1, 2):
                    with self.assertRaises(ValueError):
                        wake_observation(47, *groups, pci_detail=version)
        for tail in ((6,), (6, 0), (6, 5), (7, 1), (6, 4, 6, 4), (6, 4, 2, 1, 6, 2)):
            with self.assertRaises(ValueError):
                wake_observation(47, 2, 1, *tail, pci_detail=3)

    def test_root_access_signal(self):
        bdfs = (None, "02.0", "03.0", None, "15.0", "15.4", "16.0", "1b.0",
                "1c.0", "1c.1", "1c.2", "1c.4", "1c.5", None, "1f.3", "1f.6")
        valid = 0
        for a in (5, 6):
            for n in range(125):
                counts = (a, 1+n//25, 1+n//5%5, 1+n%5)
                index, mask = n//7, n%7+1
                for version in (False, 1, 2, 3):
                    with self.assertRaises(ValueError):
                        wake_observation(47, *counts, pci_detail=version)
                if index >= len(bdfs) or not bdfs[index]:
                    with self.assertRaises(ValueError):
                        wake_observation(47, *counts, pci_detail=4)
                    continue
                valid += 1
                result = wake_observation(47, *counts, pci_detail=4)
                self.assertEqual(result["short"], counts)
                self.assertTrue(result["long_end"])
                self.assertFalse(result["repeat_confirmed"])
                self.assertEqual(result["root_index"], index)
                self.assertEqual(result["added"], mask)
                self.assertEqual(result["matches_first"], a == 5)
                self.assertIn(f"index {index} (00:{bdfs[index]})", result["meaning"])
                self.assertIn(f"mask {mask:#x}", result["meaning"])
                self.assertIn("match" if a == 5 else "differ", result["meaning"])
                for bit, name in ((1, "I/O decode"), (2, "memory decode"), (4, "bus master")):
                    self.assertEqual(name in result["meaning"], bool(mask & bit))
                self.assertEqual(wake_observation(47, *counts, *counts, pci_detail=4),
                                 dict(result, repeat_confirmed=True))
                with self.assertRaises(ValueError):
                    wake_observation(47, *counts, 11-a, *counts[1:], pci_detail=4)
        self.assertEqual(valid, 182)
        example = (5, 1, 2, 3)
        for counts in (example[:1], example[:2], example[:3], example+(5,), example+example[:3],
                       example*3, (7, 1, 2, 3), (6, 0, 2, 3), (6, 1, 6, 3), (5, 1, 2, 6)):
            with self.assertRaises(ValueError):
                wake_observation(47, *counts, pci_detail=4)
        for a in range(1, 7):
            for b in range(1, 5):
                if (a, b) in ((2, 1), (4, 4)):
                    continue
                code = (2, 1, a, b)
                self.assertEqual(wake_observation(47, *code, pci_detail=4),
                                 wake_observation(47, *code, pci_detail=3))
        self.assertIn("first wake", wake_observation(47, 2, 1, 4, 4, pci_detail=4)["meaning"])

    def test_air_sleep_inventory(self):
        log = ("air72-s3-memory: facs=0x8ad06000 nvs=1 mapped=1 layout=1 clear=1 low=0x1000 root=0x800000 sole=1 cpu=1\n"
               "air72-s3-events: pm1=0x0000000000000001 lid_status=0 lid_enable=0 ec_enable=1\n"
               "air72-s3: inventory=1 context=1 sleep=0\n")
        self.assertTrue(verify_s3_inventory(log)["context"])
        row = ("s3-rehearsal: low=0x1000 private=0x2100000 kernel=0x800000 "
               "bytes=478 readback=1 retired=1 facs_same=1 sleep=0\n")
        base = log.replace("0x0000000000000001", "0x0").replace("ec_enable=1", "ec_enable=0") + row
        report = ("air72-events-start: route=1 pic=0xffff low=0x10000 high=0x0 control=0x0 fixed=0x0 "
                  "gpe0=0x40 gpe1=0x0 ec=0x0\n"
                  "air72-events-active: entered=1 control=0x1 fixed=0x100 gpe0=0x40 gpe1=0x0 read=1 "
                  "open=1 ac=1 ewlo=0 toggle=1 stable=1 phase=0 error=0\n"
                  "air72-events-final: exited=1 control=0x0 fixed=0x0 gpe0=0x40 gpe1=0x0 repair=1 "
                  "route=1 facs_same=1 restored=1\n"
                  "air72-events: tables=1 pass=1 sleep=0\n")
        self.assertTrue(verify_s3_inventory(base + report, event_check=True)["events"]["fixed_repaired"])
        with self.assertRaises(ValueError):
            verify_s3_inventory(base + report, rehearsal=True)
        for bad in (base, base + report*2, report + base, log + row + report, base + report + "air72-aml: refused"):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, event_check=True)
        for old, new in (("low=0x10000", "low=0x14000"), ("pic=0xffff", "pic=0xfdff"),
                         ("control=0x1", "control=0x0"), ("fixed=0x100", "fixed=0x0"),
                         ("gpe0=0x40", "gpe0=0x41"), ("ec=0x0", "ec=0x1"), ("open=1", "open=0"),
                         ("toggle=1", "toggle=0"), ("stable=1", "stable=0"), ("error=0", "error=1"),
                         ("restored=1", "restored=0"), ("pass=1", "pass=0"), ("sleep=0", "sleep=1")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(base + report.replace(old, new, 1), event_check=True)
        # The Air must have paired wake delivery with EC policy twice in the
        # same unmounted interval. Every field is independently required.
        cycles = "".join(
            f"air72-arm: cycle={n} ready=1 wrote=1 checked=1 paired=1 cleared=1 retry=0 "
            "restored=1 poisoned=0 pass=1\n" for n in (1, 2))
        awake = report.replace("gpe0=0x40 gpe1=0x0", "gpe0=0x0 gpe1=0x4004000000000")
        awake = awake.replace("air72-events-active:", cycles + "air72-events-active:")
        mount = "workspace: ready at /work/srvros-work\n"
        armed = (mount + "workspace-log: durable snapshot=boot.log monotonic_us=3\n"
                 "workspace: unmounted; USB writes disabled\n"
                 "air72-s3-usb: revoked=1 generation=1\n" + base + awake + mount +
                 "air72-s3-usb: held=1 reopened=1 generation=1\n"
                 "workspace-log: snapshot=exit.log monotonic_us=4\n")
        self.assertEqual(verify_s3_inventory(armed, arm=True)["arm_cycles"], 2)
        halt = "xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1\n"
        resume = "xhci-sleep: held=1 master_restored=1 running=1 noop=1 u0=1 sector_match=1\n"
        usb = armed.replace(base + awake, halt + base + awake + resume)
        self.assertTrue(verify_s3_inventory(usb, xhci=True)["xhci_restarted"])
        save = "xhci-state: ports=4 stopped=6 saved=1\n"
        restore = "xhci-state: restored=1 command_ring=1 resumed=4\n"
        reader = "xhci-reader: port=14 readdressed=0\n"
        state = usb.replace(halt, save + halt).replace(resume, reader + restore + resume)
        self.assertFalse(verify_s3_inventory(state, state=True)["reader_readdressed"])
        rejoined = state.replace("readdressed=0", "readdressed=1")
        self.assertTrue(verify_s3_inventory(rejoined, state=True)["reader_readdressed"])
        with self.assertRaises(ValueError):
            verify_s3_inventory(usb + reader, xhci=True)
        self.assertEqual(verify_s3_inventory(state, state=True)["endpoints_stopped"], 6)
        routing = (" dr6=0x00000000ffff0ff0 dr7=0x0000000000000400 pic_mask=0x000000000000ffff"
                   " tpr=0x0000000000000000 lint0=0x0000000000010700 lint1=0x0000000000010400 routing=1\n")
        fields = "air72-fields: gnvs=1 osys=0x2710 p80d=0x0 lids=1 pwrs=1 tcnt=4 igdm=1 clid=0x1\n"
        timer = (fields + "s3-interrupts: phase=awake-before" + routing +
                 "s3-irq: parked=1 ready=1 stopped=1\n"
                 "s3-interrupts: phase=awake-paused" + routing +
                 "s3-interrupts: phase=restored" + routing +
                 "s3-interrupts: pic_restored=1 lapic_restored=1 timer_restored=1 debug_restored=1\n"
                 "s3-interrupts: timer_delivered=1 ticks=2\n"
                 "s3-irq: unparked=1 pass=1 sleep=0\n")
        ss = ("xhci: workspace-port=13 discovered=0x281203 checked=0x1203 ready=1\n"
              "xhci-media: port=13 speed=4 packet=1024/1024\n")
        hs = ("xhci: workspace-port=2 discovered=0xe03 checked=0xe03 ready=1\n"
              "xhci-media: port=2 speed=3 packet=512/512\n")
        irq = ss + state.replace(reader, timer + reader)
        self.assertEqual(verify_s3_inventory(irq, irq=True)["workspace_speed_id"], 4)
        for port in (1, 2):
            high = irq.replace(ss, hs.replace("port=2 ", f"port={port} "))
            self.assertEqual(verify_s3_inventory(high, irq=True)["workspace_port"], port)
        self.assertEqual(verify_s3_inventory(irq.replace("port=13 ", "port=12 "), irq=True)["workspace_port"], 12)
        for link in ("", ss + ss, hs.replace("0xe03", "0x100000e03"), hs.replace("512/512", "512/1024"), hs.replace("port=2 ", "port=13 "),
                     hs.replace("speed=3", "speed=4"), hs.replace("0xe03", "0x200e03"),
                     ss.replace("checked=0x1203", "checked=0x21203"), ss.replace("ready=1", "ready=0")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(irq.replace(ss, link), irq=True)
        self.assertEqual(verify_s3_inventory(irq, irq=True)["timer_ticks"], 2)
        self.assertEqual(verify_s3_inventory(irq, irq=True)["firmware_fields"]["osys"], 0x2710)
        ecss = "air72-ecss: before=0 after=0 idle=1\n"
        gpio = "air72-gpio: base=0x801 control=0x10 enabled=1 stable=1 pad28=0xa1 pad46=0xa5\n"
        igdm = "air72-igdm: aslb=0x8ad03190 asls=0x8ad03190 mapped=1\n"
        vector = "s3-vector: low=0x1000 published=1 checked=1 withdrawn=1 retired=1 facs_same=1 sleep=0\n"
        new = irq.replace("air72-events-active:", ecss + "air72-events-active:").replace(
            fields, gpio + igdm + fields + vector)
        fresh = verify_s3_inventory(new, vector=True)
        self.assertTrue(fresh["vector_restored"] and fresh["ecss_idle"] and fresh["graphics"]["mapped"])
        self.assertEqual(fresh["gpio"]["pad28"], 0xa1)
        disabled = new.replace(gpio, "air72-gpio: base=0x0 control=0x0 enabled=0 stable=0 pad28=0x0 pad46=0x0\n")
        self.assertIsNone(verify_s3_inventory(disabled, vector=True)["gpio"]["pad46"])
        for bad in (irq, new + vector, new.replace(vector, ""), new.replace(ecss, ""), new.replace("after=0 idle", "after=3 idle"),
                    new.replace(igdm, ""), new.replace("asls=0x8ad03190", "asls=0x0"),
                    new.replace("base=0x801", "base=0x401"), new.replace("pad28=0xa1", "pad28=0x101"),
                    new.replace("withdrawn=1", "withdrawn=0"), new.replace("published=1", "published=0"),
                    new.replace("low=0x1000 published", "low=0x2000 published"),
                    new.replace(fields + vector, vector + fields), new.replace(vector, "") + vector):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, vector=True)
        # The physical USB2 run stopped at inherited ECSS=5 before
        # either arm cycle. Its USB halt and resume both succeeded.
        refusal = new.replace(cycles, "").replace(ecss, "air72-ecss: before=5 after=255 idle=0\n")
        with self.assertRaisesRegex(ValueError, "ECSS check failed.*before=5 after=unavailable.*USB recovered"):
            verify_s3_inventory(refusal, vector=True)
        for bad in (refusal.replace("reopened=1", "reopened=0"), refusal.replace("reopened=1 generation=1",
                    "reopened=1 generation=2"), refusal.replace(reader + restore, restore + reader)):
            with self.assertRaisesRegex(ValueError, "USB recovery checkpoints"):
                verify_s3_inventory(bad, vector=True)
        connection = "air72-connect: initial=5 confirm=5 requested=1 completed=1 readback=0 verified=1 poisoned=0\n"
        initialized = new.replace(cycles, connection + cycles)
        rebuilt = ("xhci-reset: halted=1 cleared=1 fresh=1 devices=4 port=13 speed=4 "
                   "serial=1 descriptors=1 geometry=1 sector=1\n")
        cold = initialized.replace(reader, rebuilt).replace(restore, restore.replace("restored=1", "restored=0"))
        edge = ("*** CLOSE THE LID NOW ***\n"
                "air72-lid: closed=1 down=200 paired=1 opened=1 up=190 early=0 before=0x100 after=0x10100 "
                "cleared=1 retry=0 restored=1 pass=1 sleep=0\n")
        source = ("air72-sources: before=0x0000000000008001 ack=1 after=0x0000000000000001 "
                  "paired=1 samples=25 final=0x1 restored=1 pass=1 sleep=0\n")
        tested = cold.replace("air72-arm: cycle=2", source+"air72-arm: cycle=2")
        pci = ("air72-pci: index=0 bdf=0x10 id=0x16268086 class=0x300 before=0x7 after=0x7 valid=1\n"
               "air72-pci: index=1 bdf=0xa0 id=0x9cb18086 class=0xc03 before=0x402 after=0x402 valid=1\n"
               "air72-pci: count=2 sleep=0\n")
        tested = "pci: devices=2 config=ecam\n"+tested.replace(rebuilt, pci+rebuilt)
        report_wake = verify_s3_inventory(tested, wake=True)
        self.assertTrue(report_wake["wake_acknowledged"])
        marker = "xhci: isolated-reader port=14 portsc=0x2202e0 attempts=0 slot=0\n"
        isolated = tested.replace(rebuilt, marker+rebuilt).replace("devices=4", "devices=3").replace(
            "resumed=4", "resumed=3")
        # Captured PCI identities and command words, simulated pause.
        functions = (
            (0x0, 0x16048086, 0x600, 0x6), (0x10, 0x16268086, 0x300, 0x7),
            (0x18, 0x160c8086, 0x403, 0x6), (0xa0, 0x9cb18086, 0xc03, 0x2),
            (0xa8, 0x9ce08086, 0x801, 0x6), (0xac, 0x9ce68086, 0xc80, 0x6),
            (0xb0, 0x9cba8086, 0x780, 0x6), (0xd8, 0x9ca08086, 0x403, 0x6),
            (0xe0, 0x9c908086, 0x604, 0x7), (0xe1, 0x9c928086, 0x604, 0x7),
            (0xe2, 0x9c948086, 0x604, 0x7), (0xe4, 0x9c988086, 0x604, 0x7),
            (0xe5, 0x9c9a8086, 0x604, 0x7), (0xf8, 0x9cc38086, 0x601, 0x7),
            (0xfb, 0x9ca28086, 0xc05, 0x3), (0xfe, 0x9ca48086, 0x1180, 0x6),
            (0x200, 0x157014e4, 0x480, 0x6), (0x300, 0x43a014e4, 0x280, 0x6),
            (0x400, 0xa801144d, 0x106, 0x6), (0x500, 0x156b8086, 0x604, 0x7),
            (0x600, 0x156b8086, 0x604, 0x7), (0x618, 0x156b8086, 0x604, 0x7),
            (0x620, 0x156b8086, 0x604, 0x7), (0x628, 0x156b8086, 0x604, 0x7),
            (0x630, 0x156b8086, 0x604, 0x7), (0x700, 0x156a8086, 0x880, 0x7),
        )
        inventory = "".join(f"air72-pci: index={i} bdf={bdf:#x} id={identity:#x} class={kind:#x} "
                            f"before={cmd:#x} after={cmd:#x} valid=1\n"
                            for i, (bdf, identity, kind, cmd) in enumerate(functions)) + "air72-pci: count=26 sleep=0\n"
        acquire = "air72-peers: acquired=1 checked=2 attempted=0xb verified=0xb bus=0\n"
        held = "".join(f"air72-peer: bus={bus} cap=0x90 status=0x0 expected={cmd:#x}\n"
                       for bus, cmd in ((2, 2), (3, 2), (4, 6), (7, 3)))
        restored = "air72-peers: held=1 checked=3 restored=1 bus=0 sleep=0\n"
        trial = isolated.replace("pci: devices=2 ", "pci: devices=26 ").replace(pci, held+restored+inventory)
        trial = trial.replace("air72-events-start:", acquire+"air72-events-start:")
        address = ("xhci: resume-links phase=address disk=13 speed=4 live=0x1203 first=0x12f1 "
                   "reader=0x2202e0 attempts=0 polls=11 stable=5\n")
        read = ("xhci: resume-links phase=read disk=13 speed=4 live=0x1203 first=0x201203 "
                "reader=0x201203 attempts=0 polls=5 stable=5\n")
        trial = trial.replace(marker, address+marker).replace("xhci-state: restored=0", read+"xhci-state: restored=0")
        results = verify_s3_inventory(trial, peers=True)["pcie_peers"]
        interval = "air72-interval: before=1 live=1 checks=4 vector_ok=1 sleep=0\n"
        lines = trial.splitlines(keepends=True)

        def take(prefix):
            row = next(line for line in lines if line.startswith(prefix))
            lines.remove(row)
            return row

        before = "".join(take(k) for k in ("air72-gpio:", "air72-igdm:", "air72-fields:",
                                           "s3-interrupts: phase=awake-before", "s3-irq: parked="))
        publication = take("s3-vector:")
        combined = "".join(lines).replace("air72-events-start:", before+"air72-events-start:").replace(
            "air72-sources:", publication+interval+"air72-sources:").replace("held=1 checked=3", "held=1 checked=5")
        policy = ("air72-policy: private=1 irq=1 darwin=1 s3=1 lid=1 usb=1 closed=1\n"
                  "air72-trace: console=1 osys_same=1 fixed=0x0000000000000000\n")
        finish = "air72-trace: stage=9 complete=1\n"
        rows = combined.splitlines(keepends=True)
        pause = "".join(row for row in rows if row.startswith(("s3-interrupts: phase=awake-before", "s3-irq: parked=")))
        prepared = policy + combined.replace(pause, "").replace("s3-vector:", pause+"s3-vector:")
        for i, anchor in enumerate(("xhci-state: ports=", "air72-s3-memory:", "air72-events-start:",
                                    "s3-interrupts: phase=awake-before", "s3-vector:", "air72-interval:",
                                    "s3-interrupts: phase=awake-paused", "xhci-reset:", "air72-s3-usb: held=")):
            step = f"air72-step: {i+1} {AIR_STEPS[i]}\n"
            if i == 8:
                pos = prepared.rindex("workspace: ready at /work/srvros-work")
                prepared = prepared[:pos]+step+finish+prepared[pos:]
            else:
                prepared = prepared.replace(anchor, step+anchor)
        self.assertEqual(verify_s3_inventory(prepared, prepared=True)["steps"], 9)
        self.assertTrue(verify_s3_inventory(prepared, peers=True)["console_trace"])
        methods = ("air72-methods: private=1 ready=1 pts=1 delay_us=100001 wak=1 ended=1 "
                   "removed=1 ec=13 io=10 stores=28 sleep=0\n")
        mirrors = "air72-mirrors: methods=1 gpio_same=1 nvs_same=1 clid_same=1\n"
        entry = ("storage: RAM-only mode; AHCI disabled\n" + ss + "workspace: ready at /work/srvros-work\n"
                 "Checking sleep resources\n" + methods + policy.replace("air72-trace:",mirrors+"air72-trace:") +
                 "PHYSICAL S3 TEST\nair72-entry: reset=1 signal=1 attended=1 sleep=0\n"
                 "workspace-log: snapshot=boot.log monotonic_us=12\n")
        start = verify_entry_start(entry)
        self.assertTrue(start["ready"] and not start["sleep_verified"] and not start["wake_verified"])
        self.assertEqual(start["revision"], 1)
        revised = entry.replace("attended=1", "attended=1 revision=2")
        self.assertEqual(verify_entry_start(revised), dict(start, revision=2))
        latest = revised.replace("revision=2", "revision=3")
        self.assertEqual(verify_entry_start(latest), dict(start, revision=3))
        self.assertEqual(wake_observation(2, 3)["meaning"], "power-button CPU return")
        self.assertEqual(wake_observation(3, 3)["meaning"], "wake events incomplete")
        self.assertEqual(wake_observation(3, 5)["meaning"], "PCI comparison passed")
        current_entry = latest.replace("revision=3", "revision=4")
        self.assertEqual(verify_entry_start(current_entry), dict(start, revision=4))
        self.assertEqual(wake_observation(4, 1, 3)["meaning"], "SCI enable readback")
        self.assertEqual(wake_observation(4, 2, 2)["meaning"], "EC initial read")
        self.assertEqual(wake_observation(4, 4, 2)["meaning"], "PCI comparison passed")
        masks = current_entry.replace("revision=4", "revision=5")
        self.assertEqual(verify_entry_start(masks), dict(start, revision=5))
        self.assertEqual(wake_observation(4, 3, 3)["meaning"], "runtime enables")
        self.assertEqual(wake_observation(5, 3, 3)["meaning"], "GPE isolation")
        self.assertEqual(wake_observation(5, 4, 1)["meaning"], "PCI commands changed")
        self.assertEqual(wake_observation(5, 4, 2)["meaning"], "PCI comparison passed")
        self.assertEqual(wake_observation(5, 4, 3)["meaning"], "fixed event enable")
        self.assertEqual(wake_observation(5, 4, 4)["meaning"], "PCI layout or access failed")
        pci = masks.replace("revision=5", "revision=6")
        self.assertEqual(verify_entry_start(pci), dict(start, revision=6))
        for a in range(1, 5):
            for b in range(1, 5):
                signal = wake_observation(6, a, b)
                self.assertEqual(signal["meaning"].startswith("USB halted,"), a == 4)
        self.assertEqual(wake_observation(6, 4, 4)["meaning"], "USB halted, downstream layout changed")
        self.assertEqual(wake_observation(6, 2, 4)["meaning"], "USB BAR write failed")
        self.assertEqual(wake_observation(6, 2, 2)["meaning"], "USB command")
        command = pci.replace("revision=6", "revision=7")
        self.assertEqual(verify_entry_start(command), dict(start, revision=7))
        for a in range(1, 5):
            for b in range(1, 5):
                meaning = wake_observation(7, a, b)["meaning"]
                self.assertEqual(meaning.startswith("USB halted,"), a >= 3)
                self.assertEqual("master revoked" in meaning, a == 4)
                self.assertEqual("master already off" in meaning, a == 3)
        self.assertEqual(wake_observation(7, 1, 4)["meaning"], "USB fence failed")
        self.assertEqual(wake_observation(7, 2, 2)["meaning"], "root conflict or USB decode")
        self.assertEqual(wake_observation(7, 2, 1)["meaning"], "USB address or assignment")
        bar = command.replace("revision=7", "revision=8")
        self.assertEqual(verify_entry_start(bar), dict(start, revision=8))
        for a in range(1, 5):
            for b in range(1, 5):
                meaning = wake_observation(8, a, b)["meaning"]
                self.assertEqual(meaning.startswith("USB halted,"), a == 4)
        self.assertEqual(wake_observation(8, 1, 4)["meaning"], "invalid USB BAR")
        self.assertEqual(wake_observation(8, 2, 1)["meaning"], "root identity or access")
        self.assertEqual(wake_observation(8, 3, 1)["meaning"], "USB assignment failed")
        self.assertEqual(wake_observation(8, 2, 2)["meaning"], "active endpoint changed")
        window = bar.replace("revision=8", "revision=9")
        self.assertEqual(verify_entry_start(window), dict(start, revision=9))
        self.assertEqual(wake_observation(9, 2, 2)["meaning"], "endpoint overlaps USB")
        for a in range(1, 5):
            for b in range(1, 5):
                self.assertEqual(wake_observation(9, a, b)["meaning"].startswith("USB halted,"), a == 4)
        self.assertEqual(wake_observation(9, 3, 3)["meaning"], "USB layout failed")
        summary = "air72-usb-base: match=1" + "".join(
            f" {k}=0x{v:016x}" for k, v in zip("header hcs1 hcs2 hcs3 hcc db rt".split(),
                (0x1000040, 0xf000020, 0x80000000, 0, 0x20000001, 0x2000, 0x1000)))
        current_entry = window.replace("revision=9", "revision=10")
        baseline = current_entry.replace("air72-entry:", summary+"\nair72-entry:")
        self.assertEqual(verify_entry_start(baseline), dict(start, revision=10))
        for bad in (current_entry, baseline+summary, baseline.replace("match=1 header", "match=0 header"),
                    baseline.replace("01000040", "01000041"), baseline.replace("0f000020", "0f000021"),
                    baseline.replace("revision=10", "revision=9"), summary+"\n"+current_entry):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        for a in range(1, 5):
            for b in range(1, 5):
                meaning = wake_observation(10, a, b)["meaning"]
                self.assertEqual(meaning.startswith("USB halted,"), a == 4 or (a == 3 and b >= 3))
        self.assertEqual(wake_observation(10, 3, 3)["meaning"], "USB halted, latency changed")
        self.assertEqual(wake_observation(10, 4, 3)["meaning"], "USB halted, root layout or access")
        actual = "air72-usb-base: match=1" + "".join(
            f" {k}=0x{v:016x}" for k, v in zip("header hcs1 hcs2 hcs3 hcc db rt".split(),
                (0x1000080, 0xf000820, 0x84000054, 0x200000a, 0x200077c1, 0x3000, 0x2000)))
        legacy = "air72-usb-legacy: offset=0x0000000000008000 id=0x0000000000000401 owned=1 quiet=1"
        reset = baseline.replace("revision=10", "revision=11").replace(summary, actual+"\n"+legacy)
        self.assertEqual(verify_entry_start(reset), dict(start, revision=11))
        for bad in (reset.replace(legacy, ""), reset+legacy, reset.replace("quiet=1", "quiet=0"),
                    reset.replace("owned=1 quiet", "owned=0 quiet"), reset.replace(actual, summary),
                    reset.replace("8000 id", "8001 id"), reset.replace("8000 id", "8ffc id"),
                    reset.replace("0401 owned", "0402 owned"), reset.replace("0401 owned", "0101 owned"),
                    reset.replace("revision=11", "revision=10"), reset.replace(legacy, "")+legacy):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        for a in range(1, 5):
            for b in range(1, 5):
                self.assertEqual(wake_observation(11, a, b)["meaning"].startswith("USB reset,"), a == 4)
        root = reset.replace("revision=11", "revision=12")
        self.assertEqual(verify_entry_start(root), dict(start, revision=12))
        with self.assertRaises(ValueError):
            verify_entry_start(root.replace(legacy, ""))
        self.assertEqual(wake_observation(11, 4, 4)["meaning"], "USB reset, both resource classes changed")
        self.assertEqual(wake_observation(12, 4, 4)["meaning"], "restored endpoint BARs and bridge resources")
        for a in range(1, 5):
            for b in range(1, 5):
                once = wake_observation(12, a, b)
                self.assertFalse(once["repeat_confirmed"])
                self.assertEqual(wake_observation(12, a, b, a, b), dict(once, repeat_confirmed=True))
                with self.assertRaises(ValueError):
                    wake_observation(12, a, b, a, b % 4 + 1)
        buses = [(0, 0), (1, 0x12020200), (2, 0x30300), (4, 0x9b0500), (5, 0x40400)]
        receipts = "\n".join(
            f"air72-root-bus: fn={fn} route=0x{route:016x} command=0x{7:016x} io=0x{0xf0:016x} "
            f"mem=0x{0xfff0:016x} pref=0x{0x1fff1:016x}" for fn, route in buses)
        bus = root.replace("revision=12", "revision=13").replace("air72-entry:", receipts+"\nair72-entry:")
        self.assertEqual(verify_entry_start(bus), dict(start, revision=13))
        for bad in (bus.replace(receipts, ""), bus+receipts, bus.replace("fn=4", "fn=5"),
                    bus.replace("12020200", "12030200"), bus.replace("12020200", "12020201"),
                    bus.replace("12020200", "12010200"), bus.replace("12020200", "12000000"),
                    bus.replace("12020200", "112020200"), bus.replace("revision=13", "revision=12"),
                    bus.replace(receipts, "")+receipts):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        self.assertEqual(wake_observation(12, 2, 3)["meaning"], "unsafe root bus route")
        self.assertEqual(wake_observation(13, 2, 3, 2, 3)["meaning"], "changed nonempty route with unsupported command")
        self.assertEqual(wake_observation(13, 2, 4)["meaning"], "empty route with unsupported command")
        for a in range(1, 5):
            for b in range(1, 5):
                once = wake_observation(13, a, b)
                self.assertFalse(once["repeat_confirmed"])
                self.assertEqual(wake_observation(13, a, b, a, b), dict(once, repeat_confirmed=True))
        fenced = bus.replace("revision=13", "revision=14")
        self.assertEqual(verify_entry_start(fenced), dict(start, revision=14))
        with self.assertRaises(ValueError):
            verify_entry_start(fenced.replace(receipts, ""))
        self.assertEqual(wake_observation(13, 3, 3)["meaning"], "both resource classes remain changed")
        self.assertEqual(wake_observation(14, 2, 3)["meaning"], "unsupported root command or active bus change")
        self.assertEqual(wake_observation(14, 2, 4)["meaning"], "root command withdrawal or readback failed")
        self.assertEqual(wake_observation(14, 3, 3)["meaning"], "unsupported endpoint and bridge layouts")
        for a in range(1, 5):
            for b in range(1, 5):
                once = wake_observation(14, a, b)
                self.assertEqual(wake_observation(14, a, b, a, b), dict(once, repeat_confirmed=True))
                if a in (1, 4):
                    self.assertEqual(once, wake_observation(13, a, b))
        high = " pref_base_hi=0x0000000000000001 pref_limit_hi=0x0000000000000002 io_hi=0x0000000000000000"
        windows = fenced.replace("revision=14", "revision=15").replace(
            receipts, "\n".join(row+high for row in receipts.splitlines()))
        self.assertEqual(verify_entry_start(windows), dict(start, revision=15))
        for bad in (windows.replace(high, "", 1), windows.replace("revision=15", "revision=14"),
                    windows.replace("pref_base_hi=0x0", "pref_base_hi=0x1"),
                    windows.replace("io_hi=0x0000000000000000", "io_hi=0x00000000ffffffff")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        self.assertEqual(wake_observation(14, 3, 2)["meaning"], "unsupported bridge window layout")
        self.assertEqual(wake_observation(15, 3, 2)["meaning"], "unsupported bridge I/O or memory encoding")
        self.assertEqual(wake_observation(15, 3, 3)["meaning"], "bridge prefetch layout or replay failed")
        for a in range(1, 5):
            for b in range(1, 5):
                once = wake_observation(15, a, b)
                self.assertEqual(wake_observation(15, a, b, a, b), dict(once, repeat_confirmed=True))
                if a != 3:
                    self.assertEqual(once, wake_observation(14, a, b))
        disabled = windows.replace("revision=15", "revision=16").replace(
            high, " pref_base_hi=0x00000000ffffffff pref_limit_hi=0x0000000000000000 io_hi=0x0000000000000000", 1)
        self.assertEqual(verify_entry_start(disabled), dict(start, revision=16))
        for bad in (disabled.replace("revision=16", "revision=15"),
                    disabled.replace("pref_limit_hi=0x0000000000000000", "pref_limit_hi=0x0000000000000001"),
                    disabled.replace("0001fff1", "0000fff0"), disabled.replace("00000000ffffffff", "00000001ffffffff"),
                    disabled.replace("io_hi=0x0000000000000000", "io_hi=0x00000000ffffffff")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        stop = ("air72-window-stop: fn=0 offset=0x0000000000000028 reason=unstable "
                "first=0x00000000ffffffff last=0x0000000000000000 sleep=0\n")
        with self.assertRaisesRegex(ValueError, "offset=.*0028 reason=unstable"):
            verify_entry_start(stop + disabled)
        with self.assertRaisesRegex(ValueError, "Malformed or repeated"):
            verify_entry_start(stop + stop + disabled)
        for a in range(1, 5):
            for b in range(1, 5):
                self.assertEqual(wake_observation(16, a, b, a, b), wake_observation(15, a, b, a, b))
        ready = "air72-thunderbolt: switch=0x0000000000000007 command=0x0000000000000007 polls=251 ready=1 sleep=0"
        clock = disabled.replace("revision=16", "revision=17").replace("air72-entry:", ready+"\nair72-entry:")
        self.assertEqual(verify_entry_start(clock), dict(start, revision=17))
        for bad in (clock.replace(ready, ""), clock+ready, clock.replace("polls=251", "polls=252"),
                    clock.replace("revision=17", "revision=16"), clock.replace("ready=1 sleep=0", "ready=0 sleep=0"),
                    clock.replace("polls=251", "polls=0"), clock.replace("0007 polls", "0003 polls")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        self.assertEqual(wake_observation(16, 4, 4)["meaning"], "restored endpoint BARs and bridge resources")
        self.assertEqual(wake_observation(17, 4, 4, 4, 4)["meaning"], "PCI verified, isolated timer delivered")
        for a in range(1, 5):
            for b in range(1, 5):
                result = wake_observation(17, a, b, a, b)
                self.assertEqual(result["meaning"].startswith("PCI verified"), a == 4)
                self.assertEqual("timer delivered" in result["meaning"], a == b == 4)
        reserved = "air72-command: direct=1 fresh=1 sleep=0"
        usb = clock.replace("revision=17", "revision=18").replace("air72-entry:", reserved+"\nair72-entry:")
        self.assertEqual(verify_entry_start(usb), dict(start, revision=18))
        for bad in (usb.replace(reserved, ""), usb+reserved, usb.replace("direct=1", "direct=0"),
                    usb.replace("fresh=1", "fresh=0"), usb.replace("revision=18", "revision=17"),
                    usb.replace(ready+"\n"+reserved, reserved+"\n"+ready)):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        for a in range(1, 5):
            for b in range(1, 5):
                result = wake_observation(18, a, b, a, b)
                self.assertEqual("completed and halted" in result["meaning"], a == b == 4)
        read_trial = usb.replace("revision=18", "revision=19").replace("fresh=1", "fresh=1 read_only=1")
        self.assertEqual(verify_entry_start(read_trial), dict(start, revision=19))
        for bad in (read_trial.replace(" read_only=1", ""), read_trial.replace("read_only=1", "read_only=0"),
                    read_trial.replace("revision=19", "revision=18"), read_trial.replace("revision=19", "revision=20")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        for a in range(1, 5):
            for b in range(1, 5):
                result = wake_observation(19, a, b, a, b)
                self.assertEqual("sector matched" in result["meaning"], a == b == 4)
        volume = read_trial.replace("revision=19", "revision=20").replace("read_only=1", "read_only=1 workspace=1")
        self.assertEqual(verify_entry_start(volume), dict(start, revision=20))
        for bad in (volume.replace("workspace=1", "workspace=0"), volume.replace("revision=20", "revision=19"),
                    volume.replace("revision=20", "revision=21"), volume.replace(" read_only=1", "")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        for a in range(1, 5):
            for b in range(1, 5):
                result = wake_observation(20, a, b, a, b)
                self.assertEqual("marker matched" in result["meaning"], a == b == 4)
        session = "session-000663317c3f5c91-00"
        receipt = volume.replace("revision=20", "revision=21").replace("read_only=1 workspace=1", "workspace=1 receipt=1")
        boot = receipt.replace("workspace-log: snapshot=boot.log",
            f"workspace-log: directory=/work/srvros-work/Logs/{session} periodic_seconds=10\n"
            "workspace-log: snapshot=boot.log").encode()
        steps = [f"air72-step: {i} {label}" for i, label in enumerate(AIR_STEPS[:5], 1)]
        wake_bytes = boot + "\n".join(["workspace: unmounted; USB writes disabled", steps[0],
            "xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1", *steps[1:],
            "air72-wake: revision=21 pm1=0x0000000000008101 lid=0x0000000000000000 context=1 vector_retired=1 timer=1 usb=1 workspace=1",
            "workspace: ready at /work/srvros-work",
            f"s3-receipt: startup_bytes={len(boot)} parked=1 inspected=1 reopened=1", ""]).encode()
        self.assertTrue(verify_wake_receipt(boot, wake_bytes, session)["wake_verified"])
        start22 = boot.replace(b"revision=21", b"revision=22")
        wake22 = wake_bytes.replace(b"revision=21", b"revision=22")
        final = wake22 + (b"s3-interrupts: timer_delivered=1 ticks=3\nair72-input: keyboard_trackpad=1\nworkspace: ready at /work/srvros-work\n"
                          b"s3-workspace: same_task=1 generation=2 mounted=1\n"
                          b"air72-s3: kernel_resumed=1 scheduler=1 workspace=1\n"
                          b"workspace-log: snapshot=exit.log monotonic_us=3450\n")
        self.assertTrue(verify_kernel_return(start22, wake22, final, session)["scheduler"])
        start23 = start22.replace(b"revision=22", b"revision=23")
        wake23 = (start23 + b"air72-home-park: pid=9 frozen=1\n" +
                  wake22[len(start22):].replace(b"revision=22", b"revision=23"))
        home = b"""air72-devices: routes=1 graphics=1 wlan=1 hda=1
air72-wlan: silicon=1 master=0
air72-panel: step=8 baseline=1 stage=8 well=4 offset=0x1000 value=0x0 shutdown=0 source=0 register=0x0 word=0x0 link=0 frames=4 crc=2 retained=0
air72-home-wake: pid=9 front=1
air72-home-resume: pid=9 smc=1 audio=2 codec=0x0000000010134208 subsystem=0x00000000106b7e00 radio_waiting=1
air72-home-shutdown: media_closed=1 audio_quiet=1 state=2 codec=0x10134208 subsystem=0x106b7e00 caps=11 tests=1 completed=1 error=0
air-bcm4360: home_started=1 published=1 connect=1 connected=1 disconnect=1 closed=1 exited=1 removed=1
air72-home-exit: pid=9 before=7 after=15 clean=1
"""
        end23 = wake23 + final[len(wake22):].replace(b"workspace-log:", home+b"workspace-log:")
        proof = verify_kernel_return(start23, wake23, end23, session)
        self.assertTrue(proof["desktop"] and proof["wifi_connected"])
        self.assertEqual((proof["audio_tests"], proof["frames_after_wake"]), (1, 8))
        start24 = start23.replace(b"revision=23", b"revision=24")
        display = b"air72-display-park: pid=9 owner=1 disk=1 blank=1 retained=1\n"
        first = b"air72-step: 1 Stopping USB"
        wake24 = wake23.replace(b"revision=23", b"revision=24").replace(first, display+first)
        end24 = wake24 + end23[len(wake23):]
        self.assertTrue(verify_kernel_return(start24, wake24, end24, session)["desktop"])
        start25 = start24.replace(b"revision=24", b"revision=25")
        sci = (b"air72-sci: quiet=1 changed=1 route=1 pic=0x000000000000ffff low=0x0000000000018029 "
               b"high=0x0000000000000000 fixed=0x0000000000000100 control=0x0000000000000001\n")
        ticks = b"s3-interrupts: timer_delivered=1 ticks=2\ns3-runtime: clock=1 interrupts=1 ticks=1\n"
        dispatch = b"air72-dispatch: sources=1 cpu=1 paused=1 parked=1\n"
        wake25 = wake24.replace(b"revision=24", b"revision=25").replace(b"air72-wake:", sci+ticks+dispatch+b"air72-wake:")
        end25 = wake25 + end24[len(wake24):]
        self.assertTrue(verify_kernel_return(start25, wake25, end25, session)["desktop"])
        self.assertTrue(verify_wake_receipt(start25, wake25, session)["sci_changed"])
        stopped = wake25.replace(ticks,b"").replace(b"cpu=1 paused=", b"cpu=0 paused=")
        self.assertFalse(verify_wake_receipt(start25, stopped, session)["cpu_ready"])
        with self.assertRaises(ValueError):
            verify_kernel_return(start25, stopped, stopped+end25[len(wake25):], session)
        for broken in (wake25.replace(sci,b""),wake25.replace(sci,sci+sci),wake25.replace(ticks,b""),
                       wake25.replace(b"changed=1 route",b"changed=0 route"),wake25.replace(b"18029",b"1c029"),
                       wake25.replace(b"route=1 pic=",b"route=0 pic="),wake25.replace(ticks+dispatch,dispatch+ticks)):
            with self.assertRaises(ValueError):
                verify_wake_receipt(start25,broken,session)
        self.assertIn("final timer",wake_observation(25,4,4)["meaning"])
        start26 = start25.replace(b"revision=25", b"revision=26")
        actual = sci.replace(b"18029",b"10fc1").replace(b"high=0x0000000000000000",b"high=0x0000000096dd0000")
        readback = b"air72-sci-readback: checked=1 low=0x0000000000010000 high=0x0000000000000000\n"
        wake26 = wake25.replace(b"revision=25", b"revision=26").replace(sci,actual+readback)
        end26 = wake26 + end25[len(wake25):]
        self.assertTrue(verify_kernel_return(start26, wake26, end26, session)["desktop"])
        self.assertTrue(verify_wake_receipt(start26, wake26, session)["sci_checked"])
        for broken in (wake26.replace(readback,b""), wake26.replace(readback,readback+readback),
                       wake26.replace(readback,readback.replace(b"10000 ",b"10fc1 ")),
                       wake26.replace(b"96dd0000",b"96dd0001"),wake26.replace(b"checked=1 low=",b"checked=0 low="),
                       wake26.replace(readback+ticks,ticks+readback)):
            with self.assertRaises(ValueError):
                verify_wake_receipt(start26,broken,session)
        from air72_power import HOME_STAGES, verify_home_checkpoints, verify_home_progress
        start27 = start26.replace(b"revision=26",b"revision=27")
        wake27 = wake26.replace(b"revision=26",b"revision=27")
        hid = b"air72-input: keyboard_trackpad=1\n"
        wlan = b"air72-wlan: silicon=1 master=0\n"
        tail = end26[len(wake26):].replace(hid,b"").replace(wlan,b"air72-pci-return: ready=1\n")
        end27 = wake27 + tail.replace(b"air72-home-resume:",hid+wlan+b"air72-home-resume:")
        stages = {}
        for name, prefix in zip(HOME_STAGES,(b"air72-s3: kernel_resumed",b"air72-pci-return:",b"air72-home-wake:",hid)):
            stages[name] = end27[:end27.index(b"\n",end27.index(prefix))+1]
            self.assertEqual(len(verify_home_progress(wake27, stages)), len(stages))
        self.assertTrue(verify_kernel_return(start27,wake27,end27,session,stages)["desktop"])
        start28 = start27.replace(b"revision=27", b"revision=28")
        wake28 = wake27.replace(b"revision=27", b"revision=28")
        pwm = b"air72-pwm: before=0x04 control=0x0 data=0x0 after=0x24 writes=5 complete=1 retained=0\n"
        def check_pwm(row):
            def updated(data):
                return data.replace(b"revision=27", b"revision=28").replace(b"air72-panel:", row + b"air72-panel:")
            return verify_kernel_return(start28, wake28, updated(end27), session,
                                        {k: updated(v) for k, v in stages.items()})["desktop"]
        self.assertTrue(check_pwm(pwm))
        self.assertTrue(check_pwm(pwm.replace(b"0x04", b"0x24").replace(b"writes=5", b"writes=4")))
        self.assertTrue(check_pwm(b"air72-pwm: before=0x24 control=0xc0000000 data=0x0ad90000 "
                                   b"after=0x24 writes=0 complete=1 retained=0\n"))
        for bad_row in (b"", pwm+pwm, pwm.replace(b"writes=5", b"writes=4"), pwm.replace(b"0x04", b"0x05"),
                        pwm.replace(b"after=0x24", b"after=0x04"), pwm.replace(b"control=0x0", b"control=0x80000000"),
                        pwm.replace(b"complete=1", b"complete=0"), pwm.replace(b"retained=0", b"retained=1")):
            with self.assertRaises(ValueError):
                check_pwm(bad_row)
        start29 = start27.replace(b"revision=27", b"revision=29")
        wake29 = wake27.replace(b"revision=27", b"revision=29")
        link = (b"air72-panel-reset: vga=0x80002900 clock=0xe0000000 buffer=0x81 transport=0x0 mask=0xffffffff "
                b"table=0 index=0 expected=0x0 observed=0x0\n"
                b"air72-ddi: saved=0x80000011 lanes=0x10 reset=1 trained=0x80000011 panel=6 stage=9 aux=0x0 "
                b"address=0x202 attempts=16 status=0x80000000 crc0=0x123 crc1=0x123 reference=0x123\n")
        def check_link(row):
            def updated(data):
                return data.replace(b"revision=27", b"revision=29").replace(b"air72-panel:", pwm+row+b"air72-panel:")
            return verify_kernel_return(start29, wake29, updated(end27), session,
                                        {k: updated(v) for k, v in stages.items()})["desktop"]
        self.assertTrue(check_link(link))
        self.assertTrue(check_link(link.replace(b"0x80000011", b"0x80010011").replace(b"lanes=0x10", b"lanes=0x10010")))
        self.assertTrue(check_link(link.replace(b"reset=1", b"reset=0").replace(b"buffer=0x81", b"buffer=0x91")))
        for bad_row in (b"", link+link, link.replace(b"lanes=0x10", b"lanes=0x0"), link.replace(b"stage=9", b"stage=5"),
                        link.replace(b"trained=0x80000011", b"trained=0x80000001"), link.replace(b"reset=1", b"reset=0"),
                        link.replace(b"0x81 ", b"0x91 "), link.replace(b"crc1=0x123", b"crc1=0x124")):
            with self.assertRaises(ValueError):
                check_link(bad_row)
        start30 = start29.replace(b"revision=29", b"revision=30")
        wake30 = wake29.replace(b"revision=29", b"revision=30")
        notice = b"air72-notice: sample=15 code=0x0000000000000040\n"
        watch = b"air72-watch: interrupted=15 code=0x0000000000000040 fresh=25\n"
        begin = b"air72-controller: begin=1 gn28=0 gn46=0 ecss=0 sleep=0\n"
        step = b"air72-step: 4 "
        def check_watch(data):
            return verify_wake_receipt(start30, wake30.replace(step, data+step), session)
        radio = b"air72-radio: pages=520 reset=0x3 chip=0x15034360 erom=0x1810a000 layout=1\n"
        def check_radio(record, revision=b"31", reset=0):
            def updated(data):
                return (data.replace(b"revision=27", b"revision="+revision).replace(step, notice+watch+begin+step)
                        .replace(b"air72-panel:", pwm+link+b"air72-panel:"))
            final = updated(end27).replace(wlan,record).replace(b"106b7e00", b"10134208", reset)
            return verify_kernel_return(updated(start27), updated(wake27), final, session,
                                        {k: updated(v) for k, v in stages.items()})["desktop"]
        self.assertTrue(check_radio(radio+wlan))
        for broken in (wlan, wlan+radio, radio+radio+wlan, radio.replace(b"520", b"519")+wlan,
                       radio.replace(b"0x3",b"0x20")+wlan, radio.replace(b"15034360",b"15034361")+wlan,
                       b"air72-radio-stop: gate=root\n"+radio+wlan, radio+wlan.replace(b"master=0",b"master=1")):
            with self.assertRaises(ValueError):
                check_radio(broken)
        window = b"air72-radio-window: primary=0x0000000018003000 saved=0x0000000018001000\n"
        self.assertTrue(check_radio(window+radio+wlan, b"32"))
        self.assertTrue(check_radio(window.replace(b"3000",b"1000")+radio.replace(b"0x3",b"0x2")+wlan, b"32"))
        for broken in (radio+wlan, radio+window+wlan, window+window+radio+wlan,
                       window.replace(b"3000",b"4000")+radio+wlan, window.replace(b"1000",b"2000")+radio+wlan,
                       window+radio.replace(b"0x3",b"0x2")+wlan):
            with self.assertRaises(ValueError):
                check_radio(broken, b"32")
        ctl = b"air72-radio-control: before=0x2810 saved=0x3c10 after=0x3c10\n"
        ok = window+ctl+radio+wlan
        for reset in (0, 2):
            self.assertTrue(check_radio(ok, b"33", reset))
        with self.assertRaises(ValueError):
            check_radio(ok, b"33", 1)
        with self.assertRaises(ValueError):
            check_radio(window+radio+wlan, b"32", 2)
        for broken in (window+radio+wlan, ctl+window+radio+wlan, window+ctl+ctl+radio+wlan,
                       ok.replace(b"2810", b"2830"), ok.replace(b"2810", b"a810"), ok.replace(b"2810", b"6810"),
                       ok.replace(b"after=0x3c10", b"after=0x2810"), ok+b"air72-radio-refused: live=0x0\n"):
            with self.assertRaises(ValueError):
                check_radio(broken, b"33")
        mtrr = b"air72-mtrr: before=0xc00 saved=0xc06 variable=0x3ff fixed=0x7ff changed=1 verified=1\n"
        cost = (b"air72-cost: phase=before cache=1 sample=1 cr0=0x80010033 pat=0x10500070406 def=0xc06 "
                b"target=0x1500 status=0x1500 modulation=0x0 smi=0 delta=0 math_us=47 memory_us=3 clock_us=37\n")
        after_cost = cost.replace(b"before", b"wake")
        def check_cache(row, linked=False, services=True, after=after_cost, pointer=None, late=False, audio=None, smc=False, keys=None, active=None, wifi=None, menu=False, usb=None, light=None, auto=None):
            def updated(data):
                version = b"revision=34" if pointer is None else b"revision=35"
                if audio is not None:
                    version = b"revision=37" if smc else b"revision=36"
                    data = data.replace(b"frozen=1\n", b"frozen=1\n"+audio[0])
                    data = data.replace(b"air72-home-resume:", audio[1]+b"air72-home-resume:")
                if keys is not None:
                    version = b"revision=38"
                    data = data.replace(b"air72-home-park:", keys[0]+b"air72-home-park:")
                    data = data.replace(b"air72-home-shutdown:", keys[1]+b"air72-home-shutdown:")
                if active is not None:
                    version = b"revision=39"
                    data = data.replace(b"air72-home: services=", active[0]+b"air72-home: services=")
                    data = data.replace(b"workspace: unmounted;", active[1]+b"workspace: unmounted;", 1)
                if wifi is not None:
                    version = b"revision=41" if menu else b"revision=40"
                    data = data.replace(b"air72-home-park:", wifi[0]+b"air72-home-park:")
                    data = data.replace(b"air72-home-shutdown:", wifi[1]+b"air72-home-shutdown:")
                    data = data.replace(b"air72-home-exit:", wifi[2]+b"air72-home-exit:")
                    data = data.replace(b"after=15 clean=1\n", b"after=15 clean=1\n"+wifi[3])
                if usb is not None:
                    version = b"revision=42"
                    data = data.replace(b"air72-input-start:", usb[0]+b"air72-input-start:")
                    data = data.replace(b"xhci-sleep: idle=", usb[1]+b"xhci-sleep: idle=")
                if light is not None:
                    version = b"revision=43"
                    data = data.replace(quiet, light[0]+quiet).replace(fresh, fresh+light[1])
                if auto is not None:
                    version = b"revision=44"
                    data = data.replace(b"air72-home-park:", auto[0]+b"air72-home-park:")
                    data = data.replace(b"air72-devices:", auto[1]+b"air72-devices:")
                    data = data.replace(hid, auto[2]+hid)
                    data = data.replace(b"air72-home-shutdown:",auto[3]+b"air72-home-shutdown:")
                return (data.replace(b"revision=27", version).replace(step, notice+watch+begin+step)
                        .replace(first, cost+first).replace(actual, actual+row if late else row+actual)
                        .replace(b"air72-panel:", after+pwm+link+b"air72-panel:"))
            final = updated(end27).replace(wlan,ok)
            if pointer is not None:
                final = final.replace(b"air-bcm4360: home_started=",pointer+b"air-bcm4360: home_started=")
            files = {k: updated(v) for k, v in stages.items()}
            at = final.index(b"\n", final.index(b"air72-home-resume:")) + 1
            if services:
                files["services.log"] = final[:at]
            if linked:
                extra = b"air72-link: worker=1 connected=1\nconcurrent output\n"
                files["link.log"] = final[:at]+extra
                final = files["link.log"]+final[at:]
            if auto is not None and b"cycle=1" in auto[0]:
                def first_cycle(data):
                    return (data.replace(b"revision=44", b"revision=45").replace(auto[0], b"")
                            .replace(request, auto[0]+request))
                return (first_cycle(updated(start27)), first_cycle(updated(wake27)), first_cycle(final),
                        {name: first_cycle(data) for name, data in files.items()})
            result = verify_kernel_return(updated(start27),updated(wake27),final,session,files)
            if auto is not None:
                return result["pci_delta"], result["automatic"]
            if light is not None:
                return result["keyboard_level"]
            if wifi is not None:
                if usb is not None:
                    return result["ethernet_deferred"]
                return result["wifi_reconnected"]
            if active is not None:
                return result["input_before"]
            return result["hotkeys"] if keys is not None else result["desktop"]
        self.assertTrue(check_cache(mtrr, True))
        with self.assertRaises(ValueError):
            check_cache(mtrr, late=True)
        capture = b"trackpad-capture: reports=80 contact_reports=74 button_reports=6 malformed=0 errors=0\n"
        pad = (b"air72-trackpad: waits=120 scans=40 uploads=50 blocked=10 served=60 "
               b"during_wait=42 pairs=0 rearmed=60 longest_us=19\n")
        self.assertTrue(check_cache(mtrr, True, pointer=capture+pad))
        quiet = b"air72-audio-park: quiet=1\n"
        retained = b"air72-audio-restore: retained=1\n"
        self.assertTrue(check_cache(mtrr, True, pointer=capture+pad, audio=(quiet, retained)))
        parked = b"air72-smc-park: epoch=1 generation=4 fan=3 lid=10\n"
        fresh = b"air72-smc-fresh: epoch=2 generation=5 fan=1 lid=2\n"
        def power_check(pre, post):
            return check_cache(mtrr, True, pointer=capture+pad, audio=(pre, post), smc=True)
        self.assertTrue(power_check(parked+quiet, retained+fresh))
        profile = b"air72-home: services=1 hotplug=0 smc=1\n"
        enabled = b"air72-hotkeys: panel=1 keyboard=1 volume=1\n"
        def key_check(before, after=b""):
            return check_cache(mtrr, True, pointer=capture+pad, audio=(parked+quiet, retained+fresh),
                               smc=True, keys=(before, after))
        self.assertEqual(key_check(profile+enabled), dict(panel=[], keyboard=[], volume=[]))
        events = (b"air72-light: key=F2 percent=19\nair72-keys: received F5 result=-4\n"
                  b"air72-keys: received F6 result=16\nair72-keys: received F5 result=0\n"
                  b"air72-audio: F12 volume=15 result=0\nair72-audio: F11 volume=10 result=-1\n")
        self.assertEqual(key_check(profile+enabled, events),
                         dict(panel=["F2"], keyboard=["F6", "F5"], volume=["F12"]))
        for bad in (profile, enabled, enabled+profile, profile+enabled*2,
                    profile+enabled.replace(b"keyboard=1", b"keyboard=0")):
            with self.assertRaises(ValueError):
                key_check(bad)
        with self.assertRaises(ValueError):
            key_check(profile+enabled, profile)
        attach = b"air72-input-start: keyboard_trackpad=1\n"
        stop = b"air72-input-park: worker=1 stopped=1 keyboard=2 trackpad=30\n"
        def active_check(begin, end):
            return check_cache(mtrr, True, pointer=capture.replace(b"80", b"40")+pad,
                               audio=(parked+quiet, retained+fresh), smc=True,
                               keys=(profile+enabled, b""), active=(begin, end))
        self.assertEqual(active_check(attach, stop), dict(keyboard=2, trackpad=30))
        for bad in ((b"", stop), (attach, b""), (attach*2, stop), (attach, stop*2),
                    (attach, stop.replace(b"stopped=1", b"stopped=0")),
                    (attach, stop.replace(b"30", b"19")), (attach+stop, b"")):
            with self.assertRaises(ValueError):
                active_check(*bad)
        lease1 = (b"air-bcm4360: address_epoch=1 discover=1 offer=1 request=1 ack=1 delivered=2 end=1 elapsed_us=40\n"
                  b"air-bcm4360: lease_epoch=1 worker=1 cleared=1 scrubbed=1 erased=1 tx=3 rx=4 syn=0 fin=0 unmaps=259\n")
        before_wifi = (b"air72-wifi-sleep: epoch=1 connected=1 auto=1\n"+lease1+
                       b"air72-wifi-park: epoch=1 worker_idle=1 dma_idle=1 pool_blank=1\n")
        after_wifi = (lease1.replace(b"epoch=1", b"epoch=2")+
                      b"air-bcm4360: exit_connected=1 epoch=2 stopped=1 cleared=1 retired=1\n")
        profiles = (b"air-bcm4360: profiles=1 saves=0 forgets=0 scans=1 auto=2 losses=0 error=0\n"
                    b"air-bcm4360: reconnect_first=1 epoch=2 complete=1 same_worker=1\n")
        complete = b"air-bcm4360-result: match=1 phase=home-complete retired=1 ready=1\n"
        def wifi_check(before=before_wifi, after=after_wifi, saved=profiles, end=complete, linked=True, menu=False, usb=None, light=None, auto=None):
            return check_cache(mtrr, linked, pointer=capture+pad, audio=(parked+quiet, retained+fresh),
                               smc=True, keys=(profile+enabled, b""), active=(attach, stop),
                               wifi=(before, after, saved, end), menu=menu, usb=usb, light=light, auto=auto)
        self.assertTrue(wifi_check())
        request = b"air72-sleep-request: source=menu epoch=1\n"
        self.assertTrue(wifi_check(before=request+before_wifi, menu=True))
        def ports(peer, saved):
            return wifi_check(before=request+before_wifi, menu=True, usb=(peer, saved))
        none = b"xhci-air72: lan_port=0 deferred=0\n"
        lan = b"xhci-air72: lan_port=12 deferred=1\n"
        four = b"xhci-state: ports=4 stopped=6 saved=1\n"
        five = b"xhci-state: ports=5 stopped=7 saved=1\n"
        self.assertFalse(ports(none, four))
        self.assertTrue(ports(lan, five))
        def keyboard(pre, post):
            return wifi_check(before=request+before_wifi, menu=True, usb=(lan, five), light=(pre, post))
        for level in (-2, 0, 48, 255):
            pre = f"air72-keyboard-park: level={level} dark=1\n".encode()
            post = f"air72-keyboard-wake: level={level} restored=1\n".encode()
            self.assertEqual(keyboard(pre, post), level)
        for bad in ((pre*2, post), (pre, post*2), (pre, b""), (b"", post),
                    (pre, post.replace(b"255", b"0")), (pre.replace(b"255", b"256"), post.replace(b"255", b"256")),
                    (pre.replace(b"dark=1", b"dark=0"), post), (pre, post.replace(b"restored=1", b"restored=0"))):
            with self.assertRaises(ValueError):
                keyboard(*bad)
        def automatic(records):
            return wifi_check(before=request+before_wifi, menu=True, usb=(lan, five),
                              light=(pre, post), auto=records)
        auto = [b"air72-check: sleep requested\n",
                b"air72-resume-pci: missing=0x2000000 bars=0x10000 windows=0x0 commands=0x2\n",
                b"air72-resume-usb: slots=2 disk=13 input=5 connected=0x3814 enabled=0x1010\n",
                b"air72-check: reconnected generation=2\n"]
        delta, acknowledged = automatic(auto)
        self.assertEqual(delta["missing"], 1 << 25)
        self.assertTrue(acknowledged)
        self.assertEqual(automatic(auto[:3]+[b""]), (delta, False))
        def two_cycles():
            begin45 = b"air72-check: sleep requested cycle=1\n"
            start45, first45, end45, files = automatic([begin45]+auto[1:])
            link45 = files["link.log"]
            park = first45[first45.index(begin45):].replace(begin45, begin45.replace(b"=1", b"=2"))
            park = (park.replace(b"epoch=1", b"epoch=2").replace(b"generation=4", b"generation=6")
                    .replace(b"air72-home-park:", b"air72-home-continue: pid=9 before=7 after=15\nair72-home-park:")
                    .replace(stop, stop+b"air72-retained: dma=1 acpi=1 paths=1 usb=1\nair72-rearm: pid=9 ready=1\n")
                    .replace(five, b"xhci-state: ports=2 stopped=4 saved=1\n")
                    .replace(f"startup_bytes={len(start45)}".encode(), f"startup_bytes={len(link45)}".encode()))
            second = link45+park
            def later(data):
                return second+(data[len(first45):].replace(b"epoch=2", b"epoch=3")
                               .replace(b"generation=5", b"generation=7").replace(b"generation=2 mounted", b"generation=4 mounted")
                               .replace(auto[3], b"air72-check: reconnected generation=3\n")
                               .replace(b"auto=2", b"auto=3").replace(b"before=7 after=15", b"before=16 after=24"))
            repeated = {"00000002-"+name: later(data) for name, data in files.items()}
            repeated["00000002-wake.log"] = second
            files.update(repeated)
            final45 = later(end45)
            result = verify_kernel_return(start45, first45, final45, session, files)
            self.assertEqual(result["cycles"], 2)
            self.assertTrue(result["automatic"] and result["first_wake"]["panel_crc"])
            for old, new in ((b"paths=1", b"paths=0"), (b"epoch=3", b"epoch=2"), (b"ports=2 stopped=4", b"ports=5 stopped=7"),
                             (b"generation=4 mounted", b"generation=2 mounted"), (b"cycle=2", b"cycle=1"),
                             (b"pid=9 before=7 after=15", b"pid=9 before=7 after=7")):
                with self.assertRaises(ValueError):
                    verify_kernel_return(start45, first45, final45.replace(old,new), session,
                                         {k: v.replace(old,new) for k,v in files.items()})
            # Revision 46 holds the driver's request across the second park.
            initial = b"air72-well: repeat=0 before=0x40000000 requested=1 after=0xc0000000\n"
            retained = b"air72-well: repeat=1 before=0xc0000000 requested=0 after=0xc0000000\n"
            def check_wells(first, second, repeat=False):
                def with_wells(data):
                    data = data.replace(f"startup_bytes={len(link45)}".encode(),
                                        f"startup_bytes={len(link45)+len(first)}".encode())
                    parts = data.replace(b"revision=45", b"revision=46").split(b"air72-pwm:")
                    return parts[0]+b"".join(w+b"air72-pwm:"+part for w,part in zip((first,second),parts[1:]))
                if repeat:
                    def trace(data):
                        return with_wells(data).replace(b"revision=46", b"revision=47").replace(
                            b"air72-retained:", b"air72-repeat: peers=1 windows=1 checked=2 bus=0 pm=0x1 ec=0x0\nair72-retained:")
                    return trace(start45), trace(first45), trace(final45), {k: trace(v) for k,v in files.items()}
                return verify_kernel_return(with_wells(start45), with_wells(first45), with_wells(final45),
                                            session, {k: with_wells(v) for k,v in files.items()})
            self.assertTrue(check_wells(initial, retained)["automatic"])
            start47, wake47, final47, logs = check_wells(initial, retained, True)
            signal = b"air72-signal: pci-detail=1\n"
            marked = start47.replace(b"air72-entry:", signal+b"air72-entry:")
            startup = verify_entry_start(marked.decode())
            self.assertEqual(startup, dict(verify_entry_start(start47.decode()), pci_detail=1))
            self.assertFalse(startup["sleep_verified"] or startup["wake_verified"])
            version2 = marked.replace(b"pci-detail=1", b"pci-detail=2")
            self.assertEqual(verify_entry_start(version2.decode()), dict(startup, pci_detail=2))
            for bad in (marked.replace(signal, signal*2), signal+start47, marked.replace(signal, signal+b"\n"),
                        signal+version2, version2.replace(b"pci-detail=2", b"pci-detail=02"),
                        version2.replace(b"pci-detail=2", b"pci-detail=3"), version2.replace(b"revision=47", b"revision=46"),
                        marked.replace(b"pci-detail=1", b"pci-detail=0"), marked.replace(b"revision=47", b"revision=46")):
                with self.assertRaisesRegex(ValueError, "PCI signal marker"):
                    verify_entry_start(bad.decode())
            with self.assertRaises(ValueError):
                verify_wake_receipt(marked, wake47, session)
            marked_wake = marked + wake47[len(start47):].replace(
                f"startup_bytes={len(start47)}".encode(), f"startup_bytes={len(marked)}".encode())
            self.assertTrue(verify_wake_receipt(marked, marked_wake, session)["wake_verified"])
            def reset_line(n):
                return f"air72-reset: waits_10ms={n}\n".encode()
            def first_receipt(row):
                return version2 + marked_wake[len(marked):].replace(b"air72-wake:", row+b"air72-wake:")
            for n in (0, 1, 100):
                proof = verify_wake_receipt(version2, first_receipt(reset_line(n)), session)
                self.assertEqual(proof["reset_waits_10ms"], n)
            for row in (b"", reset_line(0)*2, reset_line(0)+b"\n", reset_line("01"),
                        reset_line(-1), reset_line("0x1"), reset_line(101), reset_line(1000)):
                with self.assertRaisesRegex(ValueError, "reset wait count"):
                    verify_wake_receipt(version2, first_receipt(row), session)
            for old, wake in ((marked, marked_wake), (start47, wake47)):
                with self.assertRaisesRegex(ValueError, "Unexpected Air xHCI"):
                    verify_wake_receipt(old, wake.replace(b"air72-wake:", reset_line(1)+b"air72-wake:"), session)
            with self.assertRaises(ValueError):
                verify_kernel_return(start47, wake47, final47, session, logs)
            marker = b"air72-rearm: pid=9 ready=1\n"
            second47 = logs["00000002-wake.log"]
            parked = second47[:second47.index(marker)+len(marker)]
            for bad in (parked[:-1], parked.replace(b"windows=1", b"windows=0"), second47,
                        parked.replace(b"ec=0x0", b"ec=0x1"), parked[1:]):
                logs["00000002-park.log"] = bad
                with self.assertRaises(ValueError):
                    verify_kernel_return(start47, wake47, final47, session, logs)
            logs["00000002-park.log"] = parked
            partial = {k:v for k,v in logs.items() if k not in repeated}
            self.assertEqual(verify_home_progress(wake47, partial)[-1], marker.decode().strip())
            self.assertEqual(verify_kernel_return(start47, wake47, final47, session, logs)["cycles"], 2)
            # Rebase all checkpoints on the longer startup and first receipt.
            def reset_records(row):
                first = first_receipt(reset_line(100))
                link = len(logs["link.log"])
                def update(data):
                    tail = data[len(wake47):].replace(b"air72-wake:", row+b"air72-wake:")
                    return first + tail.replace(f"startup_bytes={link}".encode(),
                                                f"startup_bytes={link+len(first)-len(wake47)}".encode())
                return version2, first, update(final47), session, {k: update(v) for k,v in logs.items()}
            for n in (0, 101, 1000):
                result = verify_kernel_return(*reset_records(reset_line(n)))
                self.assertEqual(result["first_wake"]["reset_waits_10ms"], 100)
                self.assertEqual(result["reset_waits_10ms"], n)
                self.assertNotIn("reader", result)
            for row in (b"", reset_line(1)*2, reset_line(2)+b"\n", reset_line(1001)):
                with self.assertRaisesRegex(ValueError, "reset wait count"):
                    verify_kernel_return(*reset_records(row))

            policy = b"air72-reader-policy: port=14 csc=1\n"
            def reader_row(before, csc, after, prc=None):
                flags = f"csc={csc}" + (f" prc={prc}" if prc is not None else "")
                return (f"air72-reader: port=14 before=0x{before:016x} {flags} "
                        f"after=0x{after:016x} verified=1\n").encode()
            def reader_records(row, *, preamble=policy, deferred=False, alternate=False,
                               version=2, first_pre=b"", second_pre=b""):
                boot, wake, end, _, files = reset_records(reset_line(0))
                start = boot.replace(b"air72-signal:", preamble+b"air72-signal:")
                start = start.replace(b"pci-detail=2", f"pci-detail={version}".encode())
                if alternate:
                    start = start.replace(b"port=13", b"port=12")
                first = start + wake[len(boot):].replace(
                    f"startup_bytes={len(boot)}".encode(), f"startup_bytes={len(start)}".encode())
                first = first.replace(b"air72-reset:", first_pre+b"air72-reset:")
                if not deferred:
                    first = first.replace(lan, none).replace(five, four)
                link = len(files["link.log"])
                def update(data):
                    tail = data[len(wake):].replace(b"air72-retained:", row+b"air72-retained:")
                    tail = tail.replace(b"air72-reset:", second_pre+b"air72-reset:")
                    if alternate:
                        tail = tail.replace(b"disk=13 input=5 connected=0x3814 enabled=0x1010",
                                            b"disk=12 input=5 connected=0x2814 enabled=0x0810")
                    elif not deferred:
                        tail = tail.replace(b"connected=0x3814", b"connected=0x3014")
                    return first + tail.replace(f"startup_bytes={link}".encode(),
                                                f"startup_bytes={link+len(first)-len(wake)}".encode())
                return start, first, update(end), session, {k: update(v) for k,v in files.items()}
            def reader_park(records):
                return verify_home_checkpoints(records[1], {k:records[4][k] for k in partial})
            for before, csc, after, topology in (
                    (0x201343, 1, 0x201343, {}), (0x220340, 1, 0x200340, {}),
                    (0x201203, 0, 0x201203, {}), (0x200340, 0, 0x200340, {}),
                    (0x220340, 0, 0x220340, dict(deferred=True)),
                    (0x201343, 0, 0x201343, dict(alternate=True))):
                records = reader_records(reader_row(before, csc, after), **topology)
                self.assertTrue(verify_entry_start(records[0].decode())["reader_csc"])
                expected = dict(port=14, before=before, csc=bool(csc), after=after, verified=True)
                progress, sample = reader_park(records)
                self.assertEqual(progress[-1], marker.decode().strip())
                self.assertEqual(sample, expected)
                self.assertEqual(verify_kernel_return(*records)["reader"], expected)
            clear = reader_row(0x220340, 1, 0x200340)
            for bad in (b"", clear*2, clear+b"\n", clear.replace(b"port=14", b"port=13"),
                        clear.replace(b"verified=1", b"verified=0"), clear.replace(b"0x0000", b"0x"),
                        reader_row(0x220340, 1, 0x220340), reader_row(0x201343, 1, 0x201342),
                        reader_row(0x201343, 0, 0x201343), reader_row(0x220340, 0, 0x220340),
                        reader_row(0x201203, 1, 0x201203), reader_row(0x201203, 0, 0x201343),
                        reader_row(0x200342, 0, 0x200342), reader_row(0x201213, 0, 0x201213),
                        reader_row(0x200e03, 0, 0x200e03), reader_row(0xffffffff, 0, 0xffffffff)):
                records = reader_records(bad)
                with self.assertRaises(ValueError):
                    reader_park(records)
                with self.assertRaises(ValueError):
                    verify_kernel_return(*records)
            for options in (dict(preamble=b""), dict(deferred=True), dict(alternate=True)):
                with self.assertRaises(ValueError):
                    reader_park(reader_records(clear, **options))
            start, first, end, _, stages = reader_records(clear)
            for bad in (start.replace(policy, policy*2), start.replace(policy, clear),
                        start.replace(policy, policy+b"\n"), start.replace(b"pci-detail=2", b"pci-detail=1"),
                        start.replace(b"port=14 csc=1", b"port=13 csc=1")):
                with self.assertRaises(ValueError):
                    verify_entry_start(bad.decode())
            with self.assertRaises(ValueError):
                verify_wake_receipt(start, first.replace(b"air72-reset:", clear+b"air72-reset:"), session)
            for location in (b"air72-link:", b"air72-repeat:", b"air72-step: 1", b"workspace-log: snapshot=exit.log"):
                def misplaced(data):
                    return first + data[len(first):].replace(location, clear+location)
                with self.assertRaises(ValueError):
                    verify_kernel_return(start, first, misplaced(end), session, {k:misplaced(v) for k,v in stages.items()})
            # The raw halted sample is independent of the reader's status at park.
            policy3 = b"air72-reader-policy: port=14 csc=1 prc=1\n"
            def sample_line(power, reader, stable):
                return (f"air72-pre-reset: power=0x{power:016x} reader=0x{reader:016x} stable={stable}\n").encode()
            pre1 = sample_line(31, 0x802a0, 1)
            pre2 = sample_line(0, 0xffffffff, 0)
            def v3_records(row, first_pre=pre1, second_pre=pre2, **topology):
                return reader_records(row, version=3, preamble=policy3,
                                      first_pre=first_pre, second_pre=second_pre, **topology)
            for before, ack, after, topology in (
                    (0x201343, 1, 0x1343, {}), (0x220340, 1, 0x340, {}),
                    (0x201203, 0, 0x201203, {}), (0x220340, 0, 0x220340, dict(deferred=True)),
                    (0x201343, 0, 0x201343, dict(alternate=True))):
                records = v3_records(reader_row(before, ack, after, ack), **topology)
                entry = verify_entry_start(records[0].decode())
                self.assertEqual(entry["pci_detail"], 3)
                self.assertTrue(entry["reader_csc"] and entry["reader_prc"])
                expected = dict(port=14, before=before, csc=bool(ack), prc=bool(ack), after=after, verified=True)
                self.assertEqual(reader_park(records)[1], expected)
                first_sample = dict(power=31, reader=0x802a0, stable=True)
                self.assertEqual(verify_wake_receipt(records[0], records[1], session)["pre_reset"], first_sample)
                result = verify_kernel_return(*records)
                self.assertEqual(result["reader"], expected)
                self.assertEqual(result["first_wake"]["pre_reset"], first_sample)
                self.assertEqual(result["pre_reset"], dict(power=0, reader=0xffffffff, stable=False))
                self.assertEqual(result["first_wake"]["reset_waits_10ms"], 100)
                self.assertEqual(result["reset_waits_10ms"], 0)
            both = reader_row(0x201343, 1, 0x1343, 1)
            records = v3_records(both, second_pre=sample_line(2, 0x220340, 0))
            self.assertEqual(verify_kernel_return(*records)["pre_reset"], dict(power=2, reader=0x220340, stable=False))
            start3 = records[0]
            for bad in (start3.replace(policy3, policy), start3.replace(policy3, b""),
                        start3.replace(policy3, policy3*2), start3.replace(policy3, policy3+b"\n"),
                        start3.replace(b"prc=1", b"prc=0"), start3.replace(b"pci-detail=3", b"pci-detail=2"),
                        start3.replace(b"pci-detail=3", b"pci-detail=1"), start3+pre1):
                with self.assertRaises(ValueError):
                    verify_entry_start(bad.decode())
            for bad in (clear, b"", both*2, reader_row(0x201343, 1, 0x201343, 1),
                        reader_row(0x220340, 1, 0x200340, 1), reader_row(0x220340, 1, 0x20340, 1),
                        reader_row(0x201343, 1, 0x1343, 0), reader_row(0x201343, 0, 0x1343, 1),
                        reader_row(0x201343, 0, 0x201343, 0), reader_row(0x201203, 1, 0x1203, 1)):
                with self.assertRaises(ValueError):
                    reader_park(v3_records(bad))
            with self.assertRaises(ValueError):
                reader_park(reader_records(both))
            for bad in (b"", pre1*2, pre1+b"\n", pre1.replace(b"0x0000", b"0x"),
                        pre1.replace(b"1f", b"1F"), sample_line(32, 0, 1), sample_line(0, 1 << 32, 0),
                        sample_line(0, 0xffffffff, 1), sample_line(0, 0, 2)):
                for key in ("first_pre", "second_pre"):
                    with self.assertRaisesRegex(ValueError, "pre-reset"):
                        verify_kernel_return(*v3_records(both, **{key:bad}))
            for key in ("first_pre", "second_pre"):
                with self.assertRaisesRegex(ValueError, "pre-reset"):
                    verify_kernel_return(*reader_records(clear, **{key:pre1}))
            # Only the first wake carries the original root resource words.
            images = []
            for index in (1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15):
                words = ([0, 0, 0x10100, 0xf0, 0xfff0, 0x1fff1, 0xffffffff, 0, 0]
                         if 8 <= index <= 12 else [0xc0000004, 0, 0, 0, 0, 0])
                images.append(dict(index=index, parked=7, live=6, words=words))
            def image_line(index, parked, live, words):
                fields = ",".join(f"0x{v:016x}" for v in words)
                return (f"air72-root-image: index={index} parked=0x{parked:016x} "
                        f"live=0x{live:016x} words={fields}\n").encode()
            raw = b"".join(image_line(**img) for img in images)
            def v4_records(first=raw+pre1, second=pre2):
                return reader_records(both, version=4, preamble=policy3,
                                      first_pre=first, second_pre=second)
            records = v4_records()
            start4, first4, end4, _, files4 = records
            entry4 = verify_entry_start(start4.decode())
            self.assertTrue(entry4["reader_prc"] and entry4["reader_csc"])
            self.assertEqual(entry4["pci_detail"], 4)
            self.assertEqual(verify_wake_receipt(start4, first4, session)["root_images"], images)
            self.assertTrue(reader_park(records)[1]["prc"])
            result4 = verify_kernel_return(*records)
            self.assertEqual(result4["first_wake"]["root_images"], images)
            self.assertNotIn("root_images", result4)
            self.assertEqual(result4["pre_reset"], dict(power=0, reader=0xffffffff, stable=False))
            self.assertEqual(result4["reader"], verify_kernel_return(*v3_records(both))["reader"])
            for bad in (start4.replace(policy3, b""), start4.replace(policy3, policy),
                        start4.replace(b"pci-detail=4", b"pci-detail=5"), start4+raw):
                with self.assertRaises(ValueError):
                    verify_entry_start(bad.decode())
            first_row, second_row, bridge_row = (image_line(**images[n]) for n in (0, 1, 6))
            for bad in (b"", raw*2, raw+b"\n", raw.replace(first_row, b""),
                        raw.replace(second_row, first_row), raw.replace(first_row+second_row, second_row+first_row),
                        raw.replace(b"index=2 ", b"index=3 "), raw.replace(b"0x0000", b"0x"),
                        raw.replace(b"0x00000000c", b"0x00000000C")):
                with self.assertRaisesRegex(ValueError, "root image"):
                    verify_kernel_return(*v4_records(first=bad+pre1))
            for update in (dict(parked=0xffff), dict(live=0x10000), dict(words=[0]*9),
                           dict(words=[1<<32]+[0]*5), dict(words=[0xffffffff]+[0]*5)):
                bad = raw.replace(first_row, image_line(**dict(images[0], **update)))
                with self.assertRaisesRegex(ValueError, "root image"):
                    verify_kernel_return(*v4_records(first=bad+pre1))
            for words in ([0]*6, [0]*3+[0x10000]+[0]*5, [0]*3+[0xffff]+[0]*5,
                          [0]*6+[1<<32]+[0]*2, [0]*7+[0xffffffff, 0]):
                bad = raw.replace(bridge_row, image_line(**dict(images[6], words=words)))
                with self.assertRaisesRegex(ValueError, "root image"):
                    verify_kernel_return(*v4_records(first=bad+pre1))
            for wrong in (v4_records(second=raw+pre2), v3_records(both, first_pre=raw+pre1),
                          reader_records(clear, first_pre=raw), v4_records(first=pre1+raw)):
                with self.assertRaises(ValueError):
                    verify_kernel_return(*wrong)
            for location in (b"air72-link:", b"air72-repeat:", b"air72-step: 1", b"workspace-log: snapshot=exit.log"):
                def extra_image(data):
                    return first4 + data[len(first4):].replace(location, first_row+location)
                with self.assertRaises(ValueError):
                    verify_kernel_return(start4, first4, extra_image(end4), session,
                                         {k:extra_image(v) for k,v in files4.items()})
            # The two permitted root devices must match their captured
            # first-wake resources before a retained withdrawal can be claimed.
            withdrawal_policy = b"air72-withdraw-policy: roots=0x4040\n"
            pair = {6: dict(index=6, parked=6, live=6, words=[0xfed1b004, 0, 0, 0, 0, 0]),
                    14: dict(index=14, parked=3, live=1, words=[4, 0, 0, 0, 0xefa1, 0])}
            captured = b"".join(image_line(**pair.get(img["index"], img)) for img in images)
            def withdraw_line(verified=0x4040, repeat_mask=0, mei=0xc161b104, smbus=0xc161b004):
                return (f"air72-withdraw: verified=0x{verified:016x} repeated=0x{repeat_mask:016x} "
                        f"mei=0x{mei:016x} smbus=0x{smbus:016x}\n").encode()
            baseline = withdraw_line()
            second_withdrawal = withdraw_line(repeat_mask=0x4040)
            def withdrawal_records(one=baseline, two=second_withdrawal, roots=captured):
                return reader_records(both, version=4, preamble=withdrawal_policy+policy3,
                                      first_pre=one+roots+pre1, second_pre=two+pre2)
            self.assertNotIn("withdraw_policy", entry4)
            self.assertNotIn("withdrawal", result4)
            self.assertNotIn("withdrawal", result4["first_wake"])
            for verified in (0, 0x40, 0x4000, 0x4040):
                for repeat_mask in (0, 0x40, 0x4000, 0x4040):
                    records = withdrawal_records(withdraw_line(verified), withdraw_line(verified, repeat_mask))
                    if repeat_mask & ~verified:
                        with self.assertRaisesRegex(ValueError, "withdrawal"):
                            verify_home_checkpoints(records[1], records[4])
                        continue
                    self.assertTrue(verify_entry_start(records[0].decode())["withdraw_policy"])
                    expected = dict(verified=verified, repeated=0, mei=0xc161b104, smbus=0xc161b004)
                    self.assertEqual(verify_wake_receipt(*records[:2], session)["withdrawal"], expected)
                    result = verify_kernel_return(*records)
                    self.assertEqual(result["first_wake"]["withdrawal"], expected)
                    self.assertEqual(result["withdrawal"], dict(expected, repeated=repeat_mask))
            unknown = withdraw_line(0, 0, 0xc161a104, 0xc161a004)
            self.assertEqual(verify_kernel_return(*withdrawal_records(unknown, unknown, raw))["withdrawal"]["verified"], 0)
            start, first, end, _, withdraw_files = withdrawal_records()
            for bad in (start.replace(withdrawal_policy, withdrawal_policy*2),
                        start.replace(b"roots=0x4040", b"roots=0x40"),
                        start.replace(withdrawal_policy, withdrawal_policy+b"\n"),
                        start.replace(b"pci-detail=4", b"pci-detail=3"), start+baseline):
                with self.assertRaises(ValueError):
                    verify_entry_start(bad.decode())
            for bad in (b"", baseline*2, baseline+b"\n", baseline.replace(b"0x0000", b"0x"),
                        baseline.replace(b"c161", b"C161"), withdraw_line(0x4041),
                        withdraw_line(mei=0xffffffff), withdraw_line(smbus=1<<32),
                        withdraw_line(mei=0xc161b004), withdraw_line(smbus=0xc161b104)):
                for records in (withdrawal_records(one=bad), withdrawal_records(two=bad)):
                    with self.assertRaisesRegex(ValueError, "withdrawal"):
                        verify_kernel_return(*records)
            for records in (withdrawal_records(one=second_withdrawal), withdrawal_records(two=withdraw_line(0)),
                            withdrawal_records(unknown, withdraw_line(0)), v4_records(first=baseline+raw+pre1),
                            v4_records(second=second_withdrawal+pre2), v3_records(both, first_pre=baseline+pre1)):
                with self.assertRaisesRegex(ValueError, "withdrawal"):
                    verify_kernel_return(*records)
            for img in pair.values():
                for key in ("parked", "live", "words"):
                    value = img[key]^1 if key != "words" else img[key][:-1]+[1]
                    bad = captured.replace(image_line(**img), image_line(**dict(img, **{key:value})))
                    with self.assertRaisesRegex(ValueError, "withdrawal"):
                        verify_kernel_return(*withdrawal_records(roots=bad))
            for location in (b"air72-link:", b"air72-repeat:", b"air72-step: 1", b"workspace-log: snapshot=exit.log"):
                def extra_withdrawal(data):
                    return first + data[len(first):].replace(location, second_withdrawal+location)
                with self.assertRaises(ValueError):
                    verify_kernel_return(start, first, extra_withdrawal(end), session,
                                         {k:extra_withdrawal(v) for k,v in withdraw_files.items()})
            # Preserve the first cycle's timed notification. Replace only the
            # second interval, including every checkpoint that extends it.
            arm = (b"air72-arm: cycle=1 ready=1 wrote=1 checked=1 paired=1 "
                   b"cleared=1 retry=0 restored=1 poisoned=0 pass=1\n")
            early = b"air72-notice: phase=before-fields retained=1 code=0x0000000000000040\n"
            fresh_watch = b"air72-watch: interrupted=0 code=0x0000000000000000 fresh=25\n"
            def early_return(interval, extra=b""):
                def update(data):
                    return data[:len(parked)] + data[len(parked):].replace(notice+watch, interval)
                final = update(final47).replace(b"workspace-log: snapshot=exit.log", extra+b"workspace-log: snapshot=exit.log")
                return verify_kernel_return(start47, wake47, final, session, {k: update(v) for k,v in logs.items()})

            for code in (0, 0x10, 0x40, 0xce, 0xd0):
                row = early.replace(b"0040", f"{code:04x}".encode())
                self.assertEqual(early_return(arm+row+fresh_watch)["early_ec_notification"], hex(code))
            for bad in (early+fresh_watch, early+arm+fresh_watch, arm+fresh_watch+early,
                        arm+early*2+fresh_watch, arm+early+notice+watch, arm+early+watch,
                        arm+early+fresh_watch.replace(b"fresh=25", b"fresh=24"),
                        arm+early+fresh_watch.replace(b"0000 fresh", b"0040 fresh"),
                        arm.replace(b"restored=1", b"restored=0")+early+fresh_watch,
                        arm*2+early+fresh_watch):
                with self.assertRaises(ValueError):
                    early_return(bad)
            for old, new in ((b"0040", b"0020"), (b"0040", b"00ff"), (b"0040", b"040"),
                             (b"retained=1", b"retained=0"), (b"before-fields", b"after-fields")):
                with self.assertRaises(ValueError):
                    early_return(arm+early.replace(old,new)+fresh_watch)
            with self.assertRaises(ValueError):
                verify_wake_receipt(start47, wake47.replace(notice+watch, arm+early+fresh_watch), session)
            with self.assertRaises(ValueError):
                verify_entry_start((start47+early).decode())
            with self.assertRaises(ValueError):
                early_return(arm+early+fresh_watch, extra=early)
            for bad in (b"", initial, retained*2, retained.replace(b"requested=0", b"requested=1"),
                        retained.replace(b"after=0xc", b"after=0x4")):
                with self.assertRaises(ValueError):
                    check_wells(initial, bad)
            with self.assertRaises(ValueError):
                check_wells(retained, retained)
            for name in repeated:
                with self.assertRaises(ValueError):
                    verify_kernel_return(start45, first45, final45, session,
                                         {k: v for k,v in files.items() if k != name})
        two_cycles()
        for index in range(len(auto)):
            for bad in (auto[index]*2, b"air72-check: timeout requested=1\n" if index==3 else b""):
                with self.assertRaises(ValueError):
                    automatic(auto[:index]+[bad]+auto[index+1:])
        for original,wrong in ((b"disk=13",b"disk=12"), (b"0x1010",b"0x1000"), (b"0x3814",b"0x1814a")):
            with self.assertRaises(ValueError):
                automatic(auto[:2]+[auto[2].replace(original,wrong),auto[3]])
        for bad in ((lan, four), (none, five), (lan*2, five), (lan, b""), (b"", four),
                    (lan, five*2), (lan.replace(b"12", b"13"), five), (lan, five.replace(b"7", b"6"))):
            with self.assertRaises(ValueError):
                ports(*bad)
        for bad in (before_wifi, request*2+before_wifi, before_wifi+request,
                    request.replace(b"menu", b"timer")+before_wifi):
            with self.assertRaises(ValueError):
                wifi_check(before=bad, menu=True)
        self.assertTrue(wifi_check(before=before_wifi.replace(b"tx=3 rx=4", b"tx=2 rx=0"),
                                   after=after_wifi.replace(b"rx=4", b"rx=0")))
        for bad in (dict(before=before_wifi.replace(b"dma_idle=1", b"dma_idle=0")),
                    dict(before=before_wifi.replace(b"delivered=2", b"delivered=1")),
                    dict(before=before_wifi.replace(b"tx=3 rx=4", b"tx=1 rx=0")),
                    dict(after=after_wifi.replace(b"rx=4", b"rx=-1")),
                    dict(before=before_wifi+lease1), dict(before=before_wifi.replace(b"ack=1", b"ack=0")),
                    dict(after=after_wifi.replace(b"epoch=2", b"epoch=1")),
                    dict(after=after_wifi.replace(b"scrubbed=1", b"scrubbed=0")),
                    dict(saved=profiles.replace(b"auto=2", b"auto=1")),
                    dict(saved=profiles.replace(b"same_worker=1", b"same_worker=0")),
                    dict(linked=False), dict(end=b"")):
            with self.assertRaises(ValueError):
                wifi_check(**bad)
        for bad in (b"", parked*2, parked.replace(b"lid=10", b"lid=1"), fresh):
            with self.assertRaises(ValueError):
                power_check(bad+quiet, retained+fresh)
        for bad in (b"", fresh*2, fresh.replace(b"epoch=2", b"epoch=3"),
                    fresh.replace(b"generation=5", b"generation=4"), fresh.replace(b"fan=1", b"fan=0"),
                    fresh.replace(b"lid=2", b"lid=1")):
            with self.assertRaises(ValueError):
                power_check(parked+quiet, retained+bad)
        with self.assertRaises(ValueError):
            power_check(quiet+parked, retained+fresh)
        with self.assertRaises(ValueError):
            power_check(parked+quiet, fresh+retained)
        for bad in ((b"", retained), (quiet, b""), (quiet*2, retained), (quiet, retained*2),
                    (quiet.replace(b"1", b"0"), retained), (quiet, retained.replace(b"1", b"0"))):
            with self.assertRaises(ValueError):
                check_cache(mtrr, pointer=capture+pad, audio=bad)
        for broken in (b"", capture, pad+capture, capture+pad+pad, capture.replace(b"errors=0", b"errors=1")+pad,
                       capture.replace(b"80", b"59")+pad, capture+pad.replace(b"42", b"61"),
                       capture+pad.replace(b"rearmed=60", b"rearmed=59"), capture+pad.replace(b"120", b"241")):
            with self.assertRaises(ValueError):
                check_cache(mtrr, pointer=broken)
        self.assertTrue(check_cache(b"air72-mtrr: before=0xc06 saved=0xc06 variable=0x0 fixed=0x0 changed=0 verified=1\n"))
        for broken in (b"", mtrr+mtrr, mtrr.replace(b"c00", b"c06"), mtrr.replace(b"verified=1", b"verified=0"),
                       mtrr.replace(b"3ff", b"400"), mtrr.replace(b"7ff", b"800"), mtrr.replace(b"changed=1", b"changed=0")):
            with self.assertRaises(ValueError):
                check_cache(broken)
        for broken in (b"", after_cost+after_cost, after_cost.replace(b"cache=1", b"cache=0"),
                       after_cost.replace(b"c06", b"c00")):
            with self.assertRaises(ValueError):
                check_cache(mtrr, after=broken)
        for linked in (False, True):
            with self.assertRaises(ValueError):
                check_cache(mtrr, linked, False)
        self.assertEqual(check_watch(notice+watch+begin)["interrupted_sample"], 15)
        self.assertIsNone(check_watch(b"air72-watch: interrupted=0 code=0x0 fresh=25\n"+begin)["ec_notification"])
        for broken in (begin, watch+begin, notice+notice+watch+begin, notice+begin+watch,
                       (notice+watch+begin).replace(b"0040", b"0020"), notice+watch.replace(b"15", b"14")+begin,
                       notice+watch.replace(b"25", b"24")+begin, notice+watch+watch+begin):
            with self.assertRaises(ValueError):
                check_watch(broken)
        for name in stages:
            bad = stages.copy()
            del bad[name]
            with self.assertRaises(ValueError):
                verify_kernel_return(start27,wake27,end27,session,bad)
            bad[name] = stages[name].replace(b"generation=2",b"generation=3")
            with self.assertRaises(ValueError):
                verify_kernel_return(start27,wake27,end27,session,bad)
        for broken in (wake24.replace(display, b""), wake24.replace(display, display+display),
                       wake24.replace(b"pid=9 owner=", b"pid=8 owner="), wake24.replace(b"retained=1\n"+first, b"retained=0\n"+first),
                       wake24.replace(display+first, first+b"\n"+display)):
            with self.assertRaises(ValueError):
                verify_wake_receipt(start24, broken, session)
        for original_field, mutation in ((home, b""), (home, home+home), (b"pid=9 front", b"pid=10 front"),
                         (b"after=15", b"after=7"), (b"crc=2", b"crc=1"), (b"wlan=1", b"wlan=0"),
                         (b"completed=1", b"completed=0"), (b"silicon=1", b"silicon=0"),
                         (b"published=1", b"published=0"), (b"audio=2", b"audio=1")):
            with self.assertRaises(ValueError):
                verify_kernel_return(start23, wake23, end23.replace(original_field, mutation), session)
        for broken in (wake22, final[1:], final[:-1], final.replace(b"same_task=1", b"same_task=0"),
                       final.replace(b"generation=2", b"generation=1"), final.replace(b"ticks=3", b"ticks=1")):
            with self.assertRaises(ValueError):
                verify_kernel_return(start22, wake22, broken, session)
        with self.assertRaises(ValueError):
            wake_observation(22, 4, 4)
        with self.assertRaises(ValueError):
            verify_wake_receipt(boot, wake_bytes, session[:-1]+"1")
        for bad in (wake_bytes[1:],wake_bytes[:-1],wake_bytes+wake_bytes,wake_bytes.replace(b"8101 lid", b"8001 lid"),
                    wake_bytes.replace(b"0000 context", b"0001 context"),wake_bytes.replace(b"reopened=1", b"reopened=0"),
                    wake_bytes.replace(b"air72-step: 3",b"air72-step: 5")):
            with self.assertRaises(ValueError):
                verify_wake_receipt(boot,bad,session)
        for a in range(1,5):
            for b in range(1,5):
                self.assertEqual("receipt read back" in wake_observation(21,a,b,a,b)["meaning"], a==b==4)
        for bad_pattern in ((21, 4), (21, 4, 3, 4, 4), (21, 4, 2, 4),
                            (20, 4), (20, 4, 3, 4, 4), (20, 4, 2, 4),
                            (19, 4), (19, 4, 3, 4, 4), (19, 4, 2, 4), (18, 4), (18, 4, 3, 4, 4), (18, 4, 2, 4), (17, 4), (17, 4, 3, 4, 4), (17, 4, 2, 4),
                            (16, 2), (16, 1, 3, 2, 3), (16, 2, 3, 2),
                            (15, 2), (15, 3, 2, 3, 3), (15, 2, 3, 2),
                            (14, 2), (14, 2, 3, 2, 4), (14, 2, 3, 2),
                            (13, 2, 3, 2, 4), (13, 2, 3, 2), (13, 4), (12, 4), (12, 1, 2, 1), (12, 1, 2, 2, 1), (11, 4, 4, 4, 4),
                            (12, 0, 2), (12, 3, 5), (11, 4), (11, 1, 0), (11, 2, 5), (11, 5, 3), (10, 3), (10, 0, 1), (10, 1, 5), (10, 5, 2),
                            (9, 4), (9, 2, 0), (9, 2, 5), (9, 5, 3),
                            (8, 4), (8, 1, 0), (8, 0, 2), (8, 4, 5), (7, 4), (7, 5, 1), (7, 4, 0), (7, 2, 5), (6, 4), (6, 2, 0), (5, 3), (5, 4, 5), (1, 3), (2, 4), (3, 0), (3, 6), (3, 2, 2),
                            (4, 2), (4, 4, 3), (4, 0, 2), (4, 1, 0)):
            with self.assertRaises(ValueError):
                wake_observation(*bad_pattern)
        for bad in (revised+entry, revised.replace("revision=2", "revision=18"),
                    entry+"air72-source-stop: sample=15 reason=clock value=0x0 sleep=0\n",
                    entry+entry,entry.replace("signal=1","signal=0"),entry.replace("reset=1","reset=0"),
                    entry.replace("RAM-only","disk"),entry+"air72-step: 1",entry+"workspace-log: snapshot=exit.log",
                    entry.replace("boot.log","exit.log"),entry.replace("PHYSICAL S3 TEST","")):
            with self.assertRaises(ValueError):
                verify_entry_start(bad)
        current = methods + prepared.replace("air72-trace: console=", mirrors+"air72-trace: console=")
        self.assertEqual(verify_s3_inventory(current, methods=True)["pts_delay_us"], 100001)
        self.assertTrue(verify_s3_inventory(current, peers=True)["mirrors_unchanged"])
        for bad in (prepared, current+methods, current+mirrors, current.replace("100001","99999"),
                    current.replace("100001","5000000"), current.replace(methods,"")+methods,
                    *(current.replace(key+"=1", key+"=0") for key in
                      ("ready","pts","wak","ended","removed","methods","gpio_same","nvs_same","clid_same")),
                    current.replace("ec=13","ec=14"),current.replace("io=10","io=9"),
                    current.replace("stores=28","stores=27")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, methods=True)
        begin = "air72-controller: begin=1 gn28=0 gn46=0 ecss=0 sleep=0\n"
        finish_controller = ("air72-controller: delay_us=100000 sent=1 before=3 visit=1 after=3 cleared=1 "
                             "retry=0 final=0 pads=1 unsafe=0 pass=1 sleep=0\n")
        physical = current.replace("pad28=0xa1 pad46=0xa5","pad28=0x0 pad46=0x0").replace(
            "air72-step: 4 ", begin+"air72-step: 4 ").replace("air72-sources:", finish_controller+"air72-sources:")
        self.assertEqual(verify_s3_inventory(physical, controller_trial=True)["controller_delay_us"], 100000)
        dispatch = ("s3-dispatch: private=0x2110000 observed=0x2110000 kernel=0x800000 "
                    "pm1=0x1 lid=0x0 returned=1 sleep=0\n")
        resources = "air72-resources: functions=26 bridges=11 stable=1 sleep=0\n"
        resumed = physical.replace("s3-vector:",dispatch+"s3-vector:").replace(
            "s3-interrupts: phase=awake-paused",resources+"s3-interrupts: phase=awake-paused")
        self.assertTrue(verify_s3_inventory(resumed, return_trial=True)["cpu_returned"])
        with self.assertRaisesRegex(ValueError, "Unexpected wake dispatch"):
            verify_s3_inventory(resumed, controller_trial=True)
        for bad in (physical, resumed+dispatch, resumed+resources, resumed.replace(dispatch,"")+dispatch,
                    resumed.replace(resources,"")+resources, resumed.replace("bridges=11","bridges=10"),
                    *(resumed.replace(dispatch, dispatch.replace(k,v)) for k,v in (
                        ("observed=0x2110000","observed=0x0"), ("0x2110000","0x800000"), ("0x2110000","0x1000"),
                        ("kernel=0x800000","kernel=0x900000"), ("pm1=0x1","pm1=0x8001"), ("lid=0x0","lid=0x1"),
                        ("returned=1","returned=0")))):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, return_trial=True)
        with self.assertRaisesRegex(ValueError, "Unexpected physical"):
            verify_s3_inventory(physical, methods=True)
        for bad in (current, physical+begin, physical+finish_controller, physical.replace("pad46=0x0", "pad46=0x4"),
                    physical.replace(begin,"")+begin, physical.replace(finish_controller,"")+finish_controller,
                    *(physical.replace(finish_controller,finish_controller.replace(k,v)) for k,v in (
                        ("100000","99999"), ("100000","500000"), ("before=3","before=0"), ("after=3","after=5"),
                        ("sent=1","sent=0"), ("retry=0","retry=1"), ("final=0","final=3"), ("visit=1","visit=0"),
                        ("unsafe=0","unsafe=1"), ("pads=1","pads=0"), ("cleared=1","cleared=0"), ("sleep=0","sleep=1")))):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, controller_trial=True)
        for i in range(1, len(AIR_STEPS)+1):
            with self.assertRaises(ValueError):
                verify_s3_inventory(prepared.replace(f"air72-step: {i} ", ""), prepared=True)
        for changed, message in (("osys_same=0 fixed=0x0", "Physical OSYS changed"),
                                 ("osys_same=1 fixed=0x400", "PM1 wake enables")):
            with self.assertRaisesRegex(ValueError, message):
                verify_air_plan(policy.split("osys_same=")[0]+changed+"\nair72-policy: preparation refused.\n")
        with self.assertRaisesRegex(ValueError, "Private policy passed but no console plan"):
            verify_air_plan(policy.split("air72-trace:")[0]+"air72-policy: preparation refused.\n")
        late = prepared.replace(policy, "").replace("air72-s3-usb: revoked=", policy+"air72-s3-usb: revoked=")
        for bad in (combined, late, prepared+finish, prepared.replace("stage=9 complete=1", "stage=9 complete=0"),
                    prepared.replace("darwin=1", "darwin=0"), prepared.replace("osys_same=1", "osys_same=0"),
                    prepared.replace("console=1", "console=0"), prepared.replace("console=1", "original=0x123456"),
                    prepared.replace(pause, "").replace("air72-events-start:", pause+"air72-events-start:"),
                    prepared.replace(finish, "")+finish):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, prepared=True)
        self.assertFalse(verify_s3_inventory(trial, peers=True)["joined_interval"])
        self.assertTrue(verify_s3_inventory(combined, joined=True)["joined_interval"])
        self.assertTrue(verify_s3_inventory(combined, peers=True)["joined_interval"])
        for bad in (trial, combined.replace(interval, ""), combined + interval,
                    combined.replace("live=1 checks=", "live=0 checks="),
                    combined.replace("checks=4", "checks=3"), combined.replace("held=1 checked=5", "held=1 checked=3"),
                    combined.replace(publication, "") + publication,
                    combined.replace(publication+interval, interval+publication),
                    combined.replace(before, "").replace("air72-ecss:", before+"air72-ecss:"),
                    combined.replace("phase=awake-paused", "phase=restored")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, joined=True)
        high = trial.replace(ss, hs).replace("port=13 speed=4", "port=2 speed=3").replace(
            "disk=13 speed=4 live=0x1203", "disk=2 speed=3 live=0xe03")
        self.assertEqual(verify_s3_inventory(high, peers=True)["resume_links"]["read"]["disk_portsc"], 0xe03)
        for count in (256, 1001):
            late = trial.replace("polls=11 stable=5", f"polls={count} stable=5 training=0x12f1")
            sample = verify_s3_inventory(late, peers=True)["resume_links"]["address"]
            self.assertEqual((sample["polls"], sample["training"]), (count, 0x12f1))
        for bad in (late.replace("1001 stable", "1002 stable"), late.replace("1001 stable", "255 stable"),
                    late.replace("training=0x12f1", "training=0x1203"), late.replace("training=0x12f1", "training=0x801211"),
                    late.replace("training=0x12f1", "training=0x1213"), late.replace("training=0x12f1", "training=0x811"),
                    trial+"air72-source-stop: sample=15 reason=clock value=0x0 sleep=0\n",
                    trial.replace(read, ""), trial.replace(address, ""), trial+read, trial.replace("disk=13", "disk=2"),
                    trial.replace("polls=11", "polls=5"), trial.replace("polls=11", "polls=252"),
                    trial.replace("first=0x12f1", "first=0x801203"), trial.replace("stable=5", "stable=4"),
                    trial.replace("reader=0x2202e0", "reader=0x1203"), trial.replace(read, "") + read,
                    trial.replace("live=0x1203", "live=0x21203"), high.replace("live=0xe03", "live=0x1203")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, peers=True)
        self.assertEqual([d["bus"] for d in results if d["paused"]], [2, 3, 7])
        with self.assertRaises(ValueError):
            verify_s3_inventory(trial, wake=True)
        for checked, bus, expected in ((0, 4, "preflight refused for SSD"), (1, 3, "command change refused for Wi-Fi")):
            refused = trial.replace(acquire, f"air72-peers: acquired=0 checked={checked} attempted=0x0 "
                                    f"verified=0x0 bus={bus}\n").replace(source, "")
            with self.assertRaisesRegex(ValueError, expected):
                verify_s3_inventory(refused, peers=True)
        for bad in (isolated, trial+held, trial.replace(acquire, ""), trial.replace("verified=0xb", "verified=0xf"),
                    trial.replace("checked=3 restored=1", "checked=3 restored=0"), trial.replace("0x43a014e4", "0x1"),
                    trial.replace("status=0x0 expected", "status=0x20 expected"), trial.replace("cap=0x90", "cap=0x91"),
                    trial.replace("expected=0x6", "expected=0x2"), trial.replace(held+restored, restored+held),
                    trial.replace(acquire, "") + acquire, trial.replace(marker, "")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, peers=True)
        for status in (0x2202e0, 0x2002e0, 0x202e0, 0x1203, 0x221203, 0x2a0, 0):
            reader_report = verify_s3_inventory(isolated.replace("0x2202e0", hex(status)), wake=True, isolate=True)
            self.assertTrue(reader_report["reader_isolated"])
            self.assertFalse(reader_report["reader_readdressed"] or reader_report["reader_retrained"])
            self.assertEqual((reader_report["reader_portsc"], reader_report["resumed_devices"]), (status, 3))
        for status in (0x100000000, 0xffffffff, 0x12f1, 0xe03, 0x120b, 0x101203, 0x801203, 0x1202, 0x1003):
            with self.assertRaises(ValueError):
                verify_s3_inventory(isolated.replace("0x2202e0", hex(status)), wake=True)
        for bad in (tested, isolated+marker, isolated.replace(marker, "")+marker,
                    isolated.replace(marker, "").replace(pci, marker+pci), isolated.replace("slot=0", "slot=1"),
                    isolated.replace("port=14", "port=15"), isolated.replace("attempts=0", "attempts=1"),
                    isolated.replace("devices=3", "devices=4"), isolated.replace("resumed=3", "resumed=4"),
                    isolated.replace("sector=1", "sector=0")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, wake=True, isolate=True)
        self.assertEqual(report_wake["bus_master_enabled"], ["00:02.0 8086:1626"])
        for bad in (tested.replace("devices=2", "devices=3"), tested.replace("0x402", "0x406"),
                    tested.replace("bdf=0xa0", "bdf=0x10"), tested.replace("valid=1", "valid=0"),
                    tested.replace("after=0x7", "after=0x3"), tested.replace(pci, "") + pci):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, wake=True)
        clean = tested.replace("8001 ack=1", "0001 ack=0")
        self.assertFalse(verify_s3_inventory(clean, wake=True)["wake_acknowledged"])
        with self.assertRaises(ValueError):
            verify_s3_inventory(tested, reset=True)
        for bad in (cold, tested+source, source+cold, cold+source, tested+edge, tested.replace("ack=1 after=", "ack=0 after="),
                    tested.replace("8001 ack=", "8101 ack="), tested.replace("samples=25", "samples=24"),
                    tested.replace("final=0x1 restored", "final=0x8001 restored"), tested.replace("paired=1 samples", "paired=0 samples"),
                    tested.replace("restored=1 pass=1 sleep=0", "restored=0 pass=1 sleep=0"),
                    tested.replace("sector=1", "sector=0")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, wake=True)
        observed = cold.replace("air72-events-active:", edge + "air72-events-active:")
        self.assertTrue(verify_s3_inventory(observed, lid=True)["lid_signal"])
        with self.assertRaises(ValueError):
            verify_s3_inventory(observed, reset=True)
        for bad in (cold, observed + edge, edge + cold, cold + edge, observed.replace("down=200", "down=0"),
                    observed.replace("up=190", "up=24"), observed.replace("before=0x100", "before=0x10100"),
                    observed.replace("after=0x10100", "after=0x100"), observed.replace("early=0", "early=1"),
                    observed.replace("paired=1 opened", "paired=0 opened"), observed.replace("after=0x10100", "after=0xff0100")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, lid=True)
        def survey(fresh=0, late=0):
            phases = ("initial", "closed", "armed", "open", "settled")
            rows = ""
            for phase in phases:
                opened = phase in ("open", "settled")
                high = (1 << 14) if opened else 0
                if (fresh and opened) or (late and phase == "settled"):
                    high |= 1 << 48
                rows += f"air72-route: phase={phase} pm1=0x8001 gpe0=0x0 gpe1={high:#x} sci={int(opened)}\n"
            rows += f"air72-route: captured=1 observed=1 signal={fresh} late={late} sleep=0\n"
            return observed.replace("air72-lid:", rows+"air72-lid:").replace(
                "before=0x100 after=0x10100 cleared=1 retry=0 restored=1 pass=1",
                f"before=0x8001 after={0x8001 | (fresh << 16):#x} cleared=1 retry=0 restored=1 pass={fresh}")

        for fresh, late in ((0,0), (0,1), (1,0)):
            route_log = survey(fresh, late)
            observation = verify_s3_inventory(route_log, route=True)
            self.assertEqual(observation["lid_signal"], bool(fresh))
            self.assertEqual(observation["lid_route"]["late"], bool(late))
            self.assertTrue(observation["lid_route"]["samples"]["open"]["ec"])
            with self.assertRaises(ValueError):
                verify_s3_inventory(route_log, lid=True)
        missing = survey()
        self.assertFalse(verify_s3_inventory(missing, route=True)["reader_retrained"])
        trained = "xhci: reset-reader port=14 prior=0x202e0 start=0x2e0 final=0x1203 trained=1\n"
        offline = "xhci: offline-reader port=14 portsc=0x00000000002002e0 polls=2000 slot=0\n"
        partial = missing.replace(rebuilt, offline + rebuilt).replace("devices=4", "devices=3").replace(
            "resumed=4", "resumed=3")
        recovery = verify_s3_inventory(partial, route=True)
        self.assertEqual(recovery["resumed_devices"], 3)
        self.assertTrue(recovery["reader_offline"])
        self.assertFalse(recovery["reader_readdressed"] or recovery["reader_retrained"])
        for bad in (partial.replace(offline, ""), partial + offline, partial.replace(offline, trained + offline),
                    partial.replace("2002e0", "202e0"), partial.replace("slot=0", "slot=1"),
                    partial.replace("devices=3", "devices=4"), partial.replace("resumed=3", "resumed=4"),
                    partial.replace("polls=2000", "polls=20"), partial.replace("port=14", "port=13"),
                    partial.replace("serial=1", "serial=0"), partial.replace(offline, "") + offline):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, route=True)
        recovered = missing.replace(rebuilt, trained + rebuilt)
        self.assertTrue(verify_s3_inventory(recovered, route=True)["reader_retrained"])
        for bad in (missing + trained, trained + missing, recovered + trained, recovered.replace("trained=1", "trained=0"),
                    recovered.replace("final=0x1203", "final=0x202e0"), recovered.replace("port=14 prior", "port=2 prior")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, route=True)
        for bad in (observed, missing + "air72-route:\n", missing.replace("phase=open", "phase=initial"),
                    missing.replace("phase=armed", "phase=open"), missing.replace("signal=0", "signal=1"),
                    missing.replace("late=0 sleep", "late=1 sleep"), missing.replace("pm1=0x8001", "pm1=0x1"),
                    missing.replace("after=0x8001", "after=0x18001"), missing.replace("gpe0=0x0", "gpe0=0x10000000000000000"),
                    missing.replace("gpe1=0x0", "gpe1=0x1000000000000"), missing.replace("sci=1", "sci=2"),
                    missing.replace("observed=1", "observed=0"), missing.replace("restored=1 pass=0","restored=1 pass=1")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, route=True)
        result = verify_s3_inventory(cold, reset=True)
        self.assertTrue(result["controller_reset"] and not result["controller_restored"])
        with self.assertRaises(ValueError):
            verify_s3_inventory(cold, connect=True)
        for bad in (initialized, cold + reader, cold + rebuilt, cold.replace("serial=1", "serial=0"),
                    cold.replace("geometry=1", "geometry=0"), cold.replace("devices=4", "devices=3"),
                    cold.replace("restored=0 command", "restored=1 command"), cold.replace(connection, ""),
                    cold.replace(ss, hs), cold.replace(rebuilt, "") + rebuilt):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, reset=True)
        inherited = verify_s3_inventory(initialized, connect=True)
        self.assertTrue(inherited["ecss_initialized"] and inherited["ecss_initial"] == 5)
        zero = initialized.replace(connection, "air72-connect: initial=0 confirm=0 requested=0 completed=0 "
                                   "readback=0 verified=1 poisoned=0\n")
        self.assertFalse(verify_s3_inventory(zero, connect=True)["ecss_initialized"])
        for bad in (new, initialized + connection, connection + new, new + connection,
                    initialized.replace("confirm=5", "confirm=3"), initialized.replace("requested=1", "requested=0"),
                    initialized.replace("completed=1", "completed=0"), initialized.replace("readback=0", "readback=5"),
                    initialized.replace("verified=1", "verified=0"), initialized.replace("poisoned=0", "poisoned=1", 1),
                    initialized.replace("initial=5 confirm=5", "initial=3 confirm=3"),
                    zero.replace("requested=0 completed=0", "requested=1 completed=1")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, connect=True)
        absent = irq.replace(fields, "air72-fields: gnvs=0\n")
        self.assertFalse(verify_s3_inventory(absent, irq=True)["firmware_fields"]["gnvs"])
        for bad in (irq.replace("igdm=1", "igdm=0"), irq.replace(fields, ""), state, irq + timer, irq.replace(timer + reader, reader + timer),
                    irq.replace("ticks=2", "ticks=1"), irq.replace("stopped=1", "stopped=0"),
                    irq.replace("010400", "010401", 1), irq.replace("timer_restored=1", "timer_restored=0"),
                    irq.replace("unparked=1", "unparked=0"), irq.replace("000400 ", "000401 "),
                    irq.replace("phase=awake-paused", "phase=firmware-wake")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, irq=True)
        for bad in (state + reader, state.replace(reader, ""), state.replace("port=14", "port=13"),
                    state.replace("readdressed=0", "failed=disable"), state.replace(reader + restore, restore + reader),
                    usb, state + save, state.replace("stopped=6", "stopped=5"),
                    state.replace("restored=1 command_ring", "restored=0 command_ring"),
                    state.replace("resumed=4", "resumed=1"), state.replace(save + halt, halt + save),
                    state.replace(restore + resume, resume + restore)):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, state=True)
        with self.assertRaises(ValueError):
            verify_s3_inventory(state, xhci=True)
        for stale in (armed, usb + halt, usb.replace("noop=1", "noop=0"), usb.replace(halt, ""),
                      usb.replace(" stopped=3 u3=1", "").replace(" u0=1 sector_match=1", ""),
                      usb.replace("stopped=3", "stopped=2"), usb.replace("u3=1", "u3=0"),
                      usb.replace("u0=1", "u0=0"), usb.replace("sector_match=1", "sector_match=0"),
                      usb.replace(resume + mount, mount + resume), usb.replace(halt + base, base + halt),
                      usb.replace(awake + resume, resume + awake)):
            with self.assertRaises(ValueError):
                verify_s3_inventory(stale, xhci=True)
        with self.assertRaises(ValueError):
            verify_s3_inventory(usb, arm=True)
        for old, new in (("revoked=1", "revoked=0"), ("generation=1", "generation=2"),
                         ("held=1", "held=0"), ("reopened=1", "reopened=0"), (mount, ""),
                         ("durable snapshot", "snapshot"), ("cycle=1", "cycle=2"),
                         ("wrote=1", "wrote=0"), ("paired=1", "paired=0"), ("retry=0", "retry=1"),
                         ("poisoned=0", "poisoned=1"), ("ewlo=0", "ewlo=1"),
                         ("cleared=1", "cleared=0"), (cycles, cycles*2), (cycles, "")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(armed.replace(old, new, 1), arm=True)
        with self.assertRaises(ValueError):
            verify_s3_inventory(armed, event_check=True)
        with self.assertRaises(ValueError):
            verify_s3_inventory(base + report, arm=True)
        recorded = verify_s3_inventory(log + row, rehearsal=True)
        self.assertTrue(recorded["retired"])
        self.assertEqual(recorded["private_root"], 0x2100000)
        with self.assertRaises(ValueError):
            verify_s3_inventory(log + row)
        for bad in (log, row + log, log + row * 2, log + row + "s3-private:"):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad, rehearsal=True)
        for old, new in (("0x2100000", "0x800000"), ("0x2100000", "0x8ad06000"),
                         ("0x2100000", "0x100000000"), ("0x2100000", "0x2100001"),
                         ("kernel=0x800000", "kernel=0x700000"), ("low=0x1000", "low=0x2000"),
                         ("bytes=478", "bytes=4097"), ("readback=1", "readback=0"),
                         ("retired=1", "retired=0"), ("facs_same=1", "facs_same=0"), ("sleep=0","sleep=1")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(log + row.replace(old, new), rehearsal=True)
        self.assertFalse(verify_s3_inventory(log.replace("clear=1", "clear=0").replace("context=1", "context=0"))["context"])
        for old, new in (("sleep=0","sleep=1"),("low=0x1000","low=0xa0000"),("cpu=1","cpu=0"),
                         ("mapped=1","mapped=0"),("nvs=1","nvs=0"),("0x8ad06000","0x8ad06001"),
                         ("root=0x800000","root=0x100000000"), ("sole=1","sole=0")):
            with self.assertRaises(ValueError):
                verify_s3_inventory(log.replace(old,new))
        for bad in (log+log,log+"air-bcm4360-result:",log+"exception:", "air72-s3: refused=board sleep=0"):
            with self.assertRaises(ValueError):
                verify_s3_inventory(bad)

    def test_lid_cycles(self):
        log = "".join(
            f"air72-lid: open=1 sample={n*100}\n"
            f"air72-sleep: cycle={n} closed=1 sample={n*100+5} blank=1 keyboard=16\n"
            f"air72-wake: cycle={n} opened=1 sample={n*100+50} elapsed_us=5000000 lit=1 keys=1 hlt=600 returns=600\n"
            f"deskd: Home awake cycle={n} connected=1\ndeskd: desktop resumed pid=7\n" for n in (1,2))
        self.assertEqual(len(verify_sleep(log)["cycles"]),2)
        self.assertEqual(verify_sleep(log+"air72-lid: open=1 sample=300\n")["pid"],7)
        early = log.replace("deskd: desktop resumed pid=7\nair72-lid: open=1 sample=200",
                            "air72-lid: open=1 sample=200\ndeskd: desktop resumed pid=7")
        pending = early.replace("returns=600", "returns=599", 1)
        self.assertEqual(verify_sleep(pending)["cycles"][0]["returns"],599)
        for invalid in (pending.replace("sample=200","sample=150"),
                        early.replace("sample=200","sample=200\nair72-lid: open=1 sample=201"),
                        early.replace("deskd: desktop resumed pid=7\n","",1),
                        pending.replace("returns=599","returns=598"),
                        pending.replace("returns=599","returns=601")):
            with self.assertRaises(ValueError):
                verify_sleep(invalid)
        measured = pending.replace("deskd: Home awake cycle=1",
            "air72-standby: cycle=1 escape=0 ac=3 battery=0 discharging=0 mean_mw=0\ndeskd: Home awake cycle=1")
        measured = measured.replace("deskd: Home awake cycle=2",
            "air72-standby: cycle=2 escape=0 ac=0 battery=34 discharging=30 mean_mw=5012\ndeskd: Home awake cycle=2")
        measured = measured.replace("sample=250 elapsed_us=5000000", "sample=250 elapsed_us=60500000")
        self.assertEqual(verify_sleep(measured,sustained=True)["cycles"][1]["mean_mw"],5012)
        for before, after in (("escape=0","escape=1"), ("60500000","28000000"), ("ac=0","ac=1"),
                              ("mean_mw=5012","mean_mw=0"), ("discharging=30","discharging=35"),
                              ("discharging=30","discharging=9"), ("keyboard=16","keyboard=0")):
            with self.assertRaises(ValueError):
                verify_sleep(measured.replace(before,after,1),sustained=True)
        with self.assertRaises(ValueError):
            verify_sleep(log,sustained=True)
        for old, new in (("opened=1","opened=0"), ("lit=1","lit=0"), ("keys=1","keys=0"), ("connected=1","connected=0"),
                         ("5000000","30000000"), ("sample=150","sample=105"), ("pid=7","pid=8"),
                         ("cycle=2","cycle=1"), ("returns=600","returns=0"), ("blank=1","blank=0")):
            with self.assertRaises(ValueError):
                verify_sleep(log.replace(old,new,1))
        with self.assertRaises(ValueError):
            verify_sleep(log.split("air72-lid: open=1 sample=200")[0])
        with self.assertRaises(ValueError):
            verify_sleep(log+"air72-lid: deferred=1\n")

    def setUp(self):
        self.rows = [
            f"air72-power: phase={i} adaptive={a} samples=25 us=25000000 energy_us=25000000 "
            f"uj={80000000+i*1000000} polls={2500-1600*a} packets=5 beacons=0 ticks=2500 "
            "idle=2200 switches=6000 active_mhz=2200 core_c3plus_bp=123 pkg_c2_bp=0 pkg_c3_bp=0"
            for i, a in enumerate((0, 1, 1, 0))]
        self.rows.append("air72-power: windows=4 invalid=0")

    def test_fewer_polls_can_cost_the_same_energy(self):
        r = compare("\n".join(self.rows))
        self.assertEqual(r["baseline"]["package_mw"], 3260)
        self.assertEqual(r["adaptive"]["package_mw"], 3260)
        self.assertEqual(r["adaptive"]["polls_per_s"], 36)
        self.assertEqual(r["baseline"]["polls_per_s"], 100)

    def parking_log(self):
        lines = [line.replace("adaptive=", "park_c3=").replace("polls=900", "polls=2500")
                 for line in self.rows]
        lines.append("ap-owner: v=1 admitted=1 mode=native cpus=4 bsp=0 mask=15 method=monitor-c1 "
                     "rounds=32 limit_us=20000 retained=yes")
        for i in range(1, 4):
            lines.append(f"ap-owner-cpu: id={i} seen={i} signature={0x306d4} ready_us=21 rounds=32 "
                         "max_us=7 retire_us=5 state=2 fault=0 waits=44")
        lines.append("ap-owner: completed=yes retired=yes memory=retained policy_writes=0")
        for i, a in enumerate((0, 1, 1, 0)):
            lines.append(f"air72-park: phase={i} apic=2 tsc=55000000000 c3={a*54450000000} "
                         f"attempts={a},{a},{a}")
        lines.append("air72-park: mode=native edges=8 config=1032 complete=1")
        return "\n".join(lines)

    def boot_log(self):
        log = self.parking_log().replace("park_c3=", "boot_c3=").replace("0,0,0", "1,1,1")
        log += "\nair72-guard: mode=native dry_us=3001 rounds=64 peak_us=10014 total_us=635000 early=2 fired=0 passed=1"
        for i, a in enumerate((0, 1, 1, 0)):
            log += (f"\nair72-idle: phase={i} hlt={2500*(1-a)} attempts={2501*a} pending={2496*a} "
                    f"total_us={24000000*a} peak_us={10045*a}")
        return log

    def gpu_log(self):
        log = ("\nintel-idle-change: v=1 captured=31 attempted=31 verified=31 persisted=0 returned=0 "
                "apply_end=123456 restore_begin=0 restore_end=0 closed=0")
        for i in range(5):
            log += f"\nintel-idle-engine: v=1 n={i} saved=0x0040 applied=0x000a at_return=0x0 restored=0x0"
        return log

    def test_discharge(self):
        log = "\n".join(self.rows).replace("adaptive=1", "adaptive=0") + self.gpu_log()
        for i in range(60):
            us = (i+1)*2000000
            log += (f"\nair72-pack: gen={i+1} start={us-100} end={us+100} ac={int(i==0)} "
                    f"uv=8000000 ua={-1000000-1000*(i+1)} uah=5200000 soc=84")
        for i in range(4):
            start = 5000000 + i*28000000
            log += f"\nair72-pack-window: phase={i} start={start} end={start+25000000}"
        log += "\nair72-pack-result: started=1 stopped=1 rows=60 overflow=0 attempts=60 rejected=0 error=0"
        result = compare(log, discharge=True)
        self.assertEqual(result["discharge"]["battery_mw"], 8238)
        self.assertEqual(result["windows"][0]["battery_mw"], 8070)
        self.assertEqual(result["discharge"]["package_mw"], 3260)
        with self.assertRaises(ValueError):
            compare(log)
        for old, new in (("ac=0", "ac=1"), ("ua=-1010000", "ua=0"), ("gen=10 ", "gen=9 "),
                         ("uv=8000000", "uv=0"), ("attempts=60", "attempts=50"),
                         ("phase=1 start=33000000", "phase=1 start=34000000"),
                         ("overflow=0", "overflow=1"), ("adaptive=0", "adaptive=1"),
                         ("stopped=1", "stopped=0"), ("rows=60", "rows=59"),
                         ("end=114000000", "end=114000001"), ("verified=31", "verified=30")):
            self.assertIn(old, log)
            with self.assertRaises(ValueError):
                compare(log.replace(old,new), discharge=True)

    def test_panel_comparison(self):
        log = "\n".join(self.rows).replace("adaptive=1", "adaptive=0") + self.gpu_log()
        for i in range(90):
            us = (i+1)*2000000
            current = -900000 if 69_000_000 < us < 138_000_000 else -1000000
            log += (f"\nair72-pack: gen={i+1} start={us-100} end={us+100} ac={int(i==0)} "
                    f"uv=8000000 ua={current} uah=5200000 soc=84")
        for i, start in enumerate((37, 78, 106, 147)):
            log += f"\nair72-pack-window: phase={i} start={start}000000 end={start+25}000000"
        log += "\nair72-pack-result: started=1 stopped=1 rows=90 overflow=0 attempts=90 rejected=0 error=0"
        with self.assertRaises(ValueError):
            compare(log, panel=True)
        log += ("\ndesktop-panel-trial: start=5000000 dim_begin=69000000 dim_end=69000020 "
                "restore_begin=138000000 restore_end=138000020 invalid=0"
                "\nair72-backlight: saved=388 lower=194 dims=1 restores=1 refused=0 pending=0 handback=0")
        report = compare(log, panel=True)["discharge"]
        self.assertEqual(report["original"]["battery_mw"], 8000)
        self.assertEqual(report["dimmed"]["battery_mw"], 7200)
        self.assertEqual(report["battery_difference_mw"], 800)
        self.assertEqual(report["dimmed"]["package_mw"], 3260)
        self.assertEqual(report, compare(log, discharge=True)["discharge"])
        for old,new in (("lower=194","lower=195"),("handback=0","handback=1"),
                        ("restores=1","restores=0"),("dim_end=69000020","dim_end=68999999"),
                        ("restore_end=138000020 invalid=0","restore_end=138000020 invalid=1"),
                        ("start=37000000 end=62000000","start=41000000 end=66000000"),
                        ("start=147000000 end=172000000","start=141000000 end=166000000"),
                        ("ua=-900000","ua=0"),("gen=53 ","gen=52 ")):
            self.assertIn(old, log)
            with self.assertRaises(ValueError):
                compare(log.replace(old,new), panel=True)

    def test_lid_graphics_handback(self):
        def cycle(n):
            return (f"\nair72-lid: open=1 sample={100*n}"
                    f"\nair72-sleep: cycle={n} closed=1 sample={100*n+1} blank=1 keyboard=-2"
                    f"\nair72-wake: cycle={n} opened=1 sample={100*n+42} elapsed_us=4284208 lit=1 keys=1 hlt=429 returns=428"
                    f"\nair72-standby: cycle={n} escape=0 ac=3 battery=0 discharging=0 mean_mw=0"
                    f"\ndeskd: Home awake cycle={n} connected=1\ndeskd: desktop resumed pid=2")

        base = self.gpu_log() + "\ndesktop-motion: cursor_frames=316 drag_frames=59"
        legacy = ("\nintel-desktop-pace: fast=327 slow=2 acks=329 masks=2 polling=0 fallback=0"
                  "\nintel-desktop: v=1 step=9 sessions=1 frames=328 retired=329 tiles=27525 stores=5936 "
                  "invalidations=2 front=2 bound=0 active=0 fault=0 released=1")
        modern = base + "\nair72-trackpad: waits=3715"
        display = ("\nintel-desktop-pace: fast=327 slow=6 acks=333 masks=6 polling=0 fallback=0"
                   "\nintel-desktop: v=1 step=9 sessions=1 frames=328 retired=333 tiles=27525 stores=17808 "
                   "invalidations=6 front=2 bound=0 active=0 fault=0 released=1")
        events = cycle(1) + cycle(2)
        log = modern + events + display
        self.assertEqual(verify_home(log)["retired"], 333)
        self.assertEqual(verify_home(base + events + legacy)["retired"], 329)
        self.assertEqual(verify_home(modern + legacy)["retired"], 329)
        for invalid in (modern + display, modern + events + legacy, modern + cycle(1) + display,
                        log + cycle(2), log + cycle(3), log.replace("escape=0", "escape=1", 1),
                        log.replace("sample=242", "sample=201"), log.replace("pid=2", "pid=3", 1)):
            with self.assertRaises(ValueError):
                verify_home(invalid)
        for old, new in (("retired=333","retired=332"), ("stores=17808","stores=17807"),
                         ("invalidations=6","invalidations=4"), ("acks=333","acks=332"),
                         ("masks=6","masks=4"), ("fast=327","fast=326"),
                         ("fast=327 slow=6","fast=328 slow=5")):
            with self.assertRaises(ValueError):
                verify_home(log.replace(old, new))

    def test_home_graphics(self):
        log = self.gpu_log() + (
            "\ndesktop-motion: cursor_frames=188 drag_frames=180"
            "\nintel-desktop-pace: fast=199 slow=2 polling=0 fallback=0"
            "\nintel-desktop: v=1 step=9 sessions=1 frames=200 retired=201 tiles=4801 stores=5936 "
            "invalidations=2 front=2 bound=0 active=0 fault=0 released=1")
        self.assertEqual(verify_home(log), dict(frames=200, retired=201, drag_frames=180))
        cycle = log.replace("drag_frames=180", "drag_frames=0") + (
            "\nair72-battery: started=1 stopped=1 ac=7 battery=5 phase=3 attempts=13 rejected=1 error=0 fault=0"
            "\ndesktop-battery-source: reads=17 first_gen=1 last_gen=12 first_ac=1 last_ac=1 changes=2")
        self.assertEqual(verify_home(cycle, battery=True)["battery_samples"], 5)
        services = cycle.replace("ac=7 battery=5 phase=3", "ac=12 battery=0 phase=1").replace("changes=2", "changes=0") + (
            "\nair72-home: services=1 hotplug=1 smc=1"
            "\nair72-home-shutdown: media_closed=1 audio_quiet=1 state=2 codec=0x10134208 subsystem=0x106b7e00 caps=11 tests=1 completed=1 error=0"
            "\nair72-home-sensors: cpu=2 cpu_samples=10 fan=3 fan_samples=4 count=1 dim=1 raise=1 kbd_dim=2 kbd_raise=1"
            "\nair72-home-light: keyboard=1 attributes=80 baseline=1 up=1 down=1 slider=0 peak=16 level=0 auto_off=0 errors=0"
            "\nair72-brightness: changes=2 initial=388 selected=0 returned=1 errors=0")
        self.assertEqual(verify_home(services, services=True)["tones"], 1)
        self.assertEqual(verify_home(services, services=True)["safe_removals"], 0)
        exercised = verify_home(services + (
            "\nusb-hotplug: totals safe=1 keyboards=0 mice_xy=0"
            "\nusb-hotplug: totals safe=1 keyboards=1 mice_xy=0"
            "\nair72-audio: F12 volume=15 result=0\nair72-audio: F11 volume=10 result=-1"
            "\naudio-jack: present=1 output=1 playback_stopped=0 ok=1"), services=True)
        self.assertEqual((exercised["safe_removals"], exercised["keyboards"]), (1,1))
        self.assertEqual(exercised["volume_keys"], ["F12"])
        self.assertEqual(exercised["jack_routes"], ["1"])
        for old,new in (("hotplug=1","hotplug=0"), ("media_closed=1","media_closed=0"),
                        ("completed=1","completed=0"), ("fan_samples=4","fan_samples=0"),
                        ("level=0","level=16"), ("returned=1 errors","returned=0 errors"),
                        ("last_gen=12","last_gen=1"), ("audio_quiet=1","audio_quiet=0")):
            with self.assertRaises(ValueError):
                verify_home(services.replace(old,new), services=True)
        idle = cycle.replace("battery=5", "battery=35").replace("attempts=13", "attempts=43")
        idle += "\ndesktop-battery-dim: dims=1 shortest_us=60001234 input_restores=1"
        idle += "\nair72-backlight: saved=389 lower=194 dims=1 restores=1 refused=0 pending=0 handback=0"
        self.assertEqual(verify_home(idle, dim=True)["saved"], 389)
        for old, new in (("shortest_us=60001234", "shortest_us=59999999"),
                         ("input_restores=1", "input_restores=0"),
                         ("lower=194", "lower=195"), ("dims=1", "dims=0"), ("pending=0", "pending=1"),
                         ("restores=1", "restores=0"), ("handback=0", "handback=1"),
                         ("refused=0", "refused=1"), ("saved=389", "saved=139")):
            with self.assertRaises(ValueError):
                verify_home(idle.replace(old, new), dim=True)
        with self.assertRaises(ValueError):
            verify_home(cycle, dim=True)
        for old, new in (("changes=2", "changes=1"), ("last_gen=12", "last_gen=1"),
                         ("stopped=1", "stopped=0"), ("ac=7 ", "ac=6 "), ("phase=3", "phase=2"),
                         ("first_ac=1", "first_ac=0"), ("last_ac=1", "last_ac=0"),
                         ("fault=0", "fault=1"), ("reads=17", "reads=2"), ("changes=2", "changes=14")):
            with self.assertRaises(ValueError):
                verify_home(cycle.replace(old,new), battery=True)
        with self.assertRaises(ValueError):
            verify_home(cycle, battery=False)
        with self.assertRaises(ValueError):
            verify_home(log, battery=True)
        for old, new in (("drag_frames=180", "drag_frames=0"), ("fault=0", "fault=1"),
                         ("polling=0", "polling=1"), ("fallback=0", "fallback=1"),
                         ("verified=31", "verified=30"), ("retired=201", "retired=200"),
                         ("fast=199", "fast=198"), ("released=1", "released=1 released=1"),
                         ("released=1", "released=1\nair72-power: windows=4 invalid=0")):
            with self.assertRaises(ValueError):
                verify_home(log.replace(old, new))

    def test_graphics_policy(self):
        log = self.boot_log() + self.gpu_log()
        for i in range(8):
            us = 10000000 + 28000000*(i//2) + 25000000*(i%2)
            ticks = (0xffff0000 + i*19000000) & 0xffffffff
            log += f"\nair72-rc6: edge={i} before={us} after={us+1} ticks={ticks} ack=0"
        log += "\nair72-rc6: installed=1 verified=31 edges=8"
        result = compare(log, rc6=True)
        self.assertEqual(result["boot_c3"]["rc6_bp"], 9727)
        self.assertEqual(result["windows"][0]["rc6_ticks"], 19000000)
        fast = log
        for i in range(1, 8, 2):
            fast = fast.replace(f"ticks={(0xffff0000 + i*19000000) & 0xffffffff} ",
                                f"ticks={(0xffff0000 + i*19000000 + 610000) & 0xffffffff} ")
        excess = compare(fast, rc6=True)
        for row in [excess["baseline"], excess["boot_c3"], *excess["windows"]]:
            self.assertIsNone(row["rc6_bp"])
            self.assertEqual(row["rc6_nominal_bp"], 10040)
        with self.assertRaises(ValueError):
            compare(log, idle=True)
        for old, new in (("applied=0x000a", "applied=0x0040"), ("edges=8", "edges=7"),
                         ("installed=1", "installed=0"), ("verified=31 persisted", "verified=3 persisted"),
                         ("edge=3", "edge=2"), ("ack=0", "ack=1"), ("after=10000001", "after=10001001"),
                         ("ticks=4294901760", "ticks=4294967295"), ("ticks=18934464", "ticks=38000000")):
            self.assertIn(old, log)
            with self.subTest(old=old), self.assertRaises(ValueError):
                compare(log.replace(old, new, 1), rc6=True)

    def test_boot_core(self):
        log = self.boot_log()
        result = compare(log, idle=True)
        self.assertEqual(result["boot_c3"]["timer_pending"], 4992)
        self.assertEqual(result["baseline"]["boot_attempts"], 0)
        for old, new in (("1,1,1", "1,0,1"), ("rounds=64", "rounds=32"), ("pending=2496", "pending=0"),
                         ("fired=0", "fired=1"), ("early=2", "early=17"), ("hlt=2500", "hlt=0"),
                         ("peak_us=10045", "peak_us=20001"), ("mode=native dry", "mode=vm dry"),
                         ("attempts=2501", "attempts=2495"), ("boot_c3=1", "park_c3=1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                compare(log.replace(old, new, 1), idle=True)

    def test_native_parking(self):
        log = self.parking_log()
        result = compare(log, park=True)
        self.assertEqual(result["park_c3"]["peer_c3_bp"], 9900)
        self.assertEqual(result["baseline"]["peer_c3_bp"], 0)
        with self.assertRaises(ValueError):
            compare(log)
        for old, new in (("mode=native", "mode=vm"), ("edges=8", "edges=7"),
                         ("config=1032", "config=1033"), ("1,1,1", "1,0,1"),
                         ("0,0,0", "1,0,0"), ("state=2", "state=1"), ("fault=0", "fault=1"),
                         ("max_us=7", "max_us=20001"), ("apic=2", "apic=3"),
                         ("tsc=55000000000", "tsc=33"), ("c3=5445", "c3=9999"),
                         ("park_c3=1", "adaptive=1"), ("complete=1", "complete=0")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                compare(log.replace(old, new, 1), park=True)

    def test_reject(self):
        log = "\n".join(self.rows)
        for bad in (log+log, "\n".join(self.rows[1:]), log.replace("invalid=0", "invalid=1"),
                    log.replace("phase=0", "phase=1"), log.replace("adaptive=1", "adaptive=0"),
                    log.replace("samples=25", "samples=24"), log.replace("idle=2200", "idle=2501"),
                    log.replace("energy_us=25000000", "energy_us=26000000")):
            with self.assertRaises(ValueError):
                compare(bad)
