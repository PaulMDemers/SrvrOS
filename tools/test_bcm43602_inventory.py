import unittest
from pathlib import Path
from bcm43602_inventory import inventory

RELEASE = "0123456789abcdef"


def sample():
    words = []
    for i, core in enumerate((0x800, 0x812, 0x83c, 0x83e)):
        words.extend([(core << 8) | 1, 0x07000001, 3, 0x18000005 + i*4096])
    words.extend([0x1800403d, 1, 0x1008, 1, 15])
    return "\n".join([
        f"cmdline: srvros.desktop=trial srvros.desktop-release={RELEASE} srvros.bcm43602=inventory",
        "bcm43602: subsystem=0x0133106b bar0=0xc1400004 bar2=0xc1000004 command=0x6 pm=0x0 window=0x0 link=0x11",
        f"bcm43602: chip=0x1001aa52 erom=0x1810a000 words={len(words)}",
        *(f"bcm43602-rom: index={i} word=0x{word:016x}" for i, word in enumerate(words)),
        "bcm43602: captured=1 restored=1 fenced=1 unmapped=1"])


class InventoryTests(unittest.TestCase):
    def test_decode(self):
        cores = inventory(sample(), RELEASE)["cores"]
        self.assertEqual(cores[-1]["name"], "ARM CR4")
        self.assertEqual(cores[-1]["regions"][-1]["base"], "0x118004000")

    def test_native_pro121(self):
        # Only the probe lines are from hardware. Use a synthetic boot record.
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121.txt"
        text = sample().splitlines()[0] + "\n" + fixture.read_text()
        result = inventory(text, RELEASE)
        self.assertEqual(result["chip"], "0x1601aa52")
        self.assertEqual(result["rom"], "0x1810b000")
        self.assertEqual(len(result["cores"]), 11)
        self.assertEqual([(c["name"], c["revision"], c["regions"][0]["base"])
                          for c in result["cores"] if c["name"]], [
            ("ChipCommon", 48, "0x18000000"), ("D11", 49, "0x18001000"),
            ("ARM CR4", 7, "0x18002000"), ("PCIe2", 9, "0x18003000")])

    def test_reject(self):
        for old, new in [(RELEASE, "deadbeef"*2), ("index=3 ", "index=2 "), ("restored=1", "restored=0"),
                         ("aa52", "aa51"), ("083e01", "081201"), ("000f", "0003"), ("words=21", "words=20"),
                         ("=inventory", "=off"), ("0133106b", "0134106b")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(sample().replace(old, new), RELEASE)

    def test_layout(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121.txt"
        endpoint, rest = fixture.read_text().split("\n", 1)
        # Simulated bank registers combined with the previous physical ROM.
        text = "\n".join([
            sample().splitlines()[0] + " srvros.bcm43602-layout=trial", endpoint,
            "bcm43602-layout: cc=0x1 srom=0x20",
            "bcm43602-layout: cap=0x44 saved=0x2 banks=8",
            *(f"bcm43602-bank: index={i} info=0xf" for i in range(7)),
            "bcm43602-bank: index=7 info=0x23f",
            "bcm43602-layout: reads=16 bytes=983040 bank_restored=1", rest])
        ram = inventory(text, RELEASE, True)["layout"]
        self.assertEqual((ram["base"], ram["end"], ram["bytes"]), (0x180000, 0x270000, 983040))
        self.assertTrue(ram["otp_present"])
        self.assertFalse(ram["srom_present"])
        for old, new in [("bank_restored=1", "bank_restored=0"), ("info=0xf", "info=0xe"),
                         ("banks=8", "banks=9"), ("reads=16", "reads=8"),
                         ("index=7 info", "index=6 info"), ("saved=0x2", "saved=0x8"),
                         ("0000000000070000", "0000000000060000"), ("-layout=trial", "-layout=off")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(text.replace(old, new), RELEASE, True)

        halted = text.replace("layout=trial", "layout=halted").replace(
            "bcm43602-layout: cap=", "bcm43602-cr4: control=0x0 reset=0x1 status=0x0\nbcm43602-layout: cap=").replace(
            "bcm43602: chip=", "bcm43602-cr4: released=1 restored=1\nbcm43602: chip=")
        self.assertEqual(inventory(halted, RELEASE, True)["layout"], ram)
        for old, new in [("control=0x0", "control=0x4"), ("reset=0x1", "reset=0x0"),
                         ("status=0x0", "status=0x1"), ("released=1", "released=0"),
                         ("released=1 restored=1", "released=1 restored=0"), ("layout=halted", "layout=trial")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(halted.replace(old, new), RELEASE, True)

    def test_native_halted_pro121(self):
        fixtures = Path(__file__).with_name("fixtures")
        endpoint, rom = (fixtures / "bcm43602-pro121.txt").read_text().split("\n", 1)
        registers = (fixtures / "bcm43602-pro121-halted.txt").read_text()
        options = sample().splitlines()[0] + " srvros.bcm43602-layout=halted"
        text = "\n".join([options, endpoint, registers + rom])
        result = inventory(text, RELEASE, require_layout=True)
        self.assertTrue(result["cr4"]["restored"])
        ram = result["layout"]
        self.assertEqual(ram["bank_bytes"], [131072]*5 + [98304, 131072, 98304])
        self.assertEqual((ram["base"], ram["end"], ram["bytes"]), (0x180000, 0x270000, 983040))
        self.assertTrue(ram["srom_present"] and ram["otp_present"])
        # Swapping in a larger bank must disagree with the reported sum and ROM.
        with self.assertRaises(ValueError):
            inventory(text.replace("108c0b", "108c0f", 1), RELEASE, require_layout=True)

        with self.assertRaises(ValueError):
            inventory(text, RELEASE, require_startup=True)
        # Synthetic response inserted before the captured CR4 teardown.
        started = text.replace("bcm43602-layout=halted", "bcm43602-fw=start").replace(
            "bcm43602-cr4: released=",
            "bcm43602-fw: polls=3 shared=0x234000 flags=0x105 htod=0x231000 dtoh=0x231004 rings=0x231020 stable=1\n"
            "bcm43602-fw: phase=7 ready=1 stopped=1 radio_reset=1 clean=1\nbcm43602-cr4: released=")
        self.assertEqual(inventory(started, RELEASE, require_startup=True)["startup"]["version"], 5)
        for old, new in [("stopped=1", "stopped=0"), ("stable=1", "stable=0"), ("flags=0x105", "flags=0x108"),
                         ("0x234000", "0xfffffff0"), ("0x231020", "0x26fffc"), ("0x231004", "0x231000"),
                         ("polls=3", "polls=101"), ("radio_reset=1", "radio_reset=0"), ("phase=7", "phase=6")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(started.replace(old, new), RELEASE, require_startup=True)

        copied = text.replace("bcm43602-layout=halted", "bcm43602-fw=copy").replace(
            "bcm43602-cr4: released=",
            "bcm43602-copy: phase=3 verified=1 stopped=1 radio_reset=1 clean=1\nbcm43602-cr4: released=")
        self.assertTrue(inventory(copied, RELEASE, require_copy=True)["copy_verified"])
        with self.assertRaises(ValueError):
            inventory(copied, RELEASE, require_startup=True)
        with self.assertRaises(ValueError):
            inventory(started, RELEASE, require_copy=True)
        with self.assertRaises(ValueError):
            inventory(copied.replace("verified=1", "verified=0"), RELEASE, require_copy=True)

    def test_native_startup_pro121(self):
        fixtures = Path(__file__).with_name("fixtures")
        endpoint, rom = (fixtures / "bcm43602-pro121.txt").read_text().split("\n", 1)
        registers = (fixtures / "bcm43602-pro121-halted.txt").read_text().splitlines()
        reply = (fixtures / "bcm43602-pro121-start.txt").read_text().splitlines()
        options = sample().splitlines()[0] + " srvros.bcm43602-fw=start"
        text = "\n".join([options, endpoint, *registers[:-1], *reply, registers[-1], rom])
        result = inventory(text, RELEASE, require_startup=True)
        self.assertEqual(result["startup"], {
            "shared": "0x1de30c", "flags": "0x20005", "version": 5,
            "htod": "0x269ff8", "dtoh": "0x269ffc", "rings": "0x269b88",
            "polls": 8, "stopped": True,
        })
        with self.assertRaises(ValueError):
            inventory(text.replace(reply[-1], ""), RELEASE, require_startup=True)

    def ring_log(self, records):
        fixtures = Path(__file__).with_name("fixtures")
        endpoint, rom = (fixtures / "bcm43602-pro121.txt").read_text().split("\n", 1)
        registers = (fixtures / "bcm43602-pro121-halted.txt").read_text().splitlines()
        header, stop = (fixtures / "bcm43602-pro121-start.txt").read_text().splitlines()
        options = sample().splitlines()[0] + " srvros.bcm43602-fw=rings"
        return "\n".join([options, endpoint, *registers[:-1], header, *records, stop, registers[-1], rom])

    def test_native_dma_root_without_translation(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-isolation.txt"
        text = sample().splitlines()[0] + " srvros.bcm43602-dma=observe\n" + fixture.read_text()
        result = inventory(text, RELEASE, require_isolation=True)
        self.assertEqual((result["gsts"], result["other_masters"]), ("0x41000000", 23))
        self.assertTrue(result["root_present"])
        self.assertFalse(result["translation"] or result["domain_verified"] or result["live_allowed"])
        with self.assertRaises(ValueError):
            inventory(text.replace("translation=0", "translation=1"), RELEASE, require_isolation=True)

    def test_ssd_inherited_ranges(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-engines.txt"
        head = sample().splitlines()[0] + " srvros.storage=ram srvros.bcm43602-dma=engines"
        lines = [head, *fixture.read_text().splitlines()]
        old = "\n".join(lines)
        with self.assertRaises(ValueError):
            inventory(old, RELEASE, require_ssd=True)
        inventory(old, RELEASE, require_engines=True)
        i = lines.index("bcm43602-engine: rid=1024 sampled=1 unmapped=1")+1
        lines[i:i] = ["bcm43602-ssd: stable=1 wide=1",
                      "bcm43602-ssd: buffer=0 base=0x2000 bytes=1024 type=0 begin=0x1000 end=0x4000 tag=0",
                      "bcm43602-ssd: buffer=1 base=0x2400 bytes=256 type=0 begin=0x1000 end=0x4000 tag=0"]
        lines[-1:-1] = ["bcm43602-ssd: buffer=0 late_tag=7 match=1",
                        "bcm43602-ssd: buffer=1 late_tag=7 match=1"]
        text = "\n".join(lines)
        def replay(data):
            return inventory(data, RELEASE, require_ssd=True)["ssd"]
        result = replay(text)
        self.assertTrue(result["same_page"] and result["command_list"]["allocator_exposure"])
        self.assertEqual(result["received_fis"]["census_match"], "xHCI")
        self.assertFalse(result["ownership_verified"] or result["overlap"])
        self.assertTrue(replay(text.replace("0x2400", "0x2300"))["overlap"])
        self.assertFalse(replay(text.replace("0x2400 bytes=256", "0x3000 bytes=4096"))["same_page"])
        # Reproduce the native page relationships with synthetic addresses.
        proof = (text.replace("0x2400", "0x3000").replace("type=0", "type=5")
                          .replace("tag=0", "tag=1").replace("late_tag=7 match=1", "late_tag=1 match=0"))
        reserved = replay(proof)
        records = proof.splitlines()
        early = next(i for i,line in enumerate(records) if line.startswith("bcm43602-ssd: buffer=1 base="))
        records.insert(early+1, "bcm43602-pin: installed=1")
        records.insert(-1, "bcm43602-pin: held=1")
        pinned = "\n".join(records)
        self.assertEqual(inventory(pinned, RELEASE, require_pins=True)["ssd"]["pinned_pages"], 2)
        for bad in (proof, pinned.replace("held=1", "held=0"), pinned.replace("installed=1", "installed=0"),
                    pinned.replace("type=5", "type=0"), pinned.replace("late_tag=1", "late_tag=0"),
                    pinned.replace("0x3000", "0x2400"), pinned + "\nbcm43602-pin: held=1"):
            with self.assertRaises(ValueError):
                inventory(bad, RELEASE, require_pins=True)
        self.assertFalse(reserved["same_page"] or reserved["overlap"] or reserved["ownership_verified"])
        for name in ("command_list", "received_fis"):
            row = reserved[name]
            self.assertEqual((row["memory"], row["early_tag"], row["late_tag"], row["census_match"]),
                             ("bootloader reclaimable", "reserved", "reserved", "none"))
            self.assertFalse(row["allocator_exposure"])
        for original, bad in [("stable=1 wide", "stable=0 wide"), ("0x2000", "0x2001"),
                              ("0x2400", "0x8000000000"), ("0x4000", "0x2200"),
                              ("tag=7 match=1", "tag=0 match=1"), ("match=1", "match=2"),
                              ("bytes=256", "bytes=512"), ("type=0", "type=9"),
                              ("0x0000000041000000 translation=0", "0x00000000c1000000 translation=1")]:
            with self.subTest(original=original), self.assertRaises(ValueError):
                replay(text.replace(original, bad, 1 if original=="match=1" else -1))

    def test_native_inherited_engines(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-engines.txt"
        head = sample().splitlines()[0] + " srvros.storage=ram srvros.bcm43602-dma=engines"
        result = inventory(head + "\n" + fixture.read_text(), RELEASE, require_engines=True)
        audit = result["audit"]
        engines = audit["inherited"]
        for name in ("xhci", "hda"):
            self.assertEqual(engines[name]["activity"], "no_run_bits")
        self.assertEqual(engines["camera"]["activity"], "unknown")
        self.assertEqual(engines["ahci"]["activity"], "enabled_or_busy")
        for sample_row in engines["ahci"]["samples"]:
            self.assertEqual((sample_row["list_running"], sample_row["receive_running"],
                              sample_row["issued_or_active"]), (1, 1, 0))
        pages = audit["driver_pages"]
        self.assertEqual((pages["usb_pages"], pages["hda_pages"], pages["other_tagged_pages"]), (57, 189, 0))
        self.assertFalse(audit["quiescence_verified"] or result["translation"] or result["live_allowed"])

    def test_engine_audit(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-requesters.txt"
        records = fixture.read_text().splitlines()
        head = sample().splitlines()[0] + " srvros.storage=ram srvros.bcm43602-dma=engines"
        lines = [head, *records[:7]]
        for rid, values in [(160, "xhci: sample={} run=1 halted=0 resetting=0 not_ready=0 command_running=0"),
                            (216, "hda: sample={} link=1 corb=0 rirb=0 position=0 streams=8 running=0"),
                            (1024, "ahci: sample={} enabled=1 ports=1 start=0 fis=1 list_running=0 receive_running=1 issued_or_active=0")]:
            lines.append(f"bcm43602-engine: rid={rid} command=6 power=0 pending=2")
            lines.extend("bcm43602-" + values.format(i) for i in range(2))
            lines.append(f"bcm43602-engine: rid={rid} sampled=1 unmapped=1")
        lines += ["bcm43602-engine: rid=512 command=6 power=0 pending=0",
                  "bcm43602-engines: complete=1 camera_mmio=0 peer_writes=0", *records[7:-1],
                  "bcm43602-owners: usb_ok=1 usb_pages=60 hda_ok=1 hda_pages=189 dma_before=251 dma_after=251",
                  records[-1]]
        text = "\n".join(lines)
        audit = inventory(text, RELEASE, require_engines=True)["audit"]
        self.assertEqual(audit["driver_pages"]["other_tagged_pages"], 2)
        self.assertEqual(audit["inherited"]["camera"]["activity"], "unknown")
        self.assertEqual(audit["inherited"]["hda"]["activity"], "no_run_bits")
        self.assertEqual(audit["inherited"]["ahci"]["activity"], "enabled_or_busy")
        self.assertFalse(audit["quiescence_verified"])
        for old,new in [("camera_mmio=0","camera_mmio=1"), ("sampled=1","sampled=0"),
                        ("hda_pages=189","hda_pages=188"), ("ports=1","ports=2"),
                        ("running=0","running=9"), ("storage=ram","storage=disk"),
                        ("dma=engines","dma=requesters"),("peer_writes=0","peer_writes=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(text.replace(old,new), RELEASE, require_engines=True)

    def test_native_requester_snapshots(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-requesters.txt"
        text = sample().splitlines()[0] + " srvros.bcm43602-dma=requesters\n" + fixture.read_text()
        result = inventory(text, RELEASE, require_requesters=True)
        peers = result["requesters"]
        rows = peers["functions"]
        self.assertEqual(len(rows), 26)
        self.assertEqual(peers["early_enabled"], peers["late_enabled"])
        self.assertEqual(set(rows) - set(peers["early_enabled"]), {"00:02.0", "00:1f.3", "03:00.0"})
        self.assertEqual(sum(rows[k]["bridge"] for k in peers["early_enabled"]), 11)
        self.assertEqual({k: (r["early"], r["late"]) for k, r in rows.items()
                          if r["early"] != r["late"]}, {"00:1b.0": (6, 0x406)})
        self.assertFalse(result["translation"] or result["live_allowed"])

    def test_requesters(self):
        from bcm43602_requesters import baseline
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-isolation.txt"
        head = sample().splitlines()[0] + " srvros.bcm43602-dma=requesters"
        lines = [head, *fixture.read_text().splitlines()]
        for name, row in baseline().items():
            rid = int(name[:2], 16)*256 + int(name[3:5], 16)*8 + int(name[-1])
            early = 2 if name in ("00:1f.3", "03:00.0") else 6
            late = 2 if name == "02:00.0" else early
            lines.append(f"bcm43602-peer: rid={rid} id={row['id']} class_rev={row['class_rev']} "
                         f"header={row['header']} buses={row['buses']} early={early} late={late}")
        lines.append("bcm43602-peers: count=26 early=23 late=22 stable=1 fenced=1 live_allowed=0")
        text = "\n".join(lines)
        result = inventory(text, RELEASE, require_requesters=True)
        self.assertEqual(result["requesters"]["disabled"], ["02:00.0"])
        self.assertFalse(result["live_allowed"])
        wifi = next(line for line in lines if "rid=768 " in line)
        for old, new in [(wifi, wifi[:-1]+"6"), (wifi, lines[-2]), (wifi, ""), ("rid=768 ", "rid=769 "),
                         ("buses=197376 ", "buses=196608 "), ("stable=1", "stable=0"),
                         ("other_masters=23", "other_masters=22"), ("late=22", "late=23"),
                         ("dma=requesters", "dma=observe")]:
            self.assertIn(old, text)
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(text.replace(old, new), RELEASE, require_requesters=True)

    def test_dma_observation(self):
        gap = "bcm43602-dma: gap_begin=0x00000000fed20000 gap_end=0x00000000ffd70000"
        records = [sample().splitlines()[0] + " srvros.bcm43602-dma=observe", gap,
                   "bcm43602-dma: rid=0300 bridge=00:1c.2 unit=fed91000 other_masters=5",
                   "bcm43602-dma: sample=0 gsts=0x0 translation=0 root_present=0",
                   "bcm43602-dma: sample=1 gsts=0x0 translation=0 root_present=0",
                   "bcm43602-dma: unmapped=1", gap,
                   "bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0"]
        text = "\n".join(records)
        self.assertFalse(inventory(text, RELEASE, require_isolation=True)["translation"])
        on = "\n".join(v for v in records if v != gap).replace("0x0 translation=0 root_present=0",
                                                              "0xc0000000 translation=1 root_present=1")
        result = inventory(on, RELEASE, require_isolation=True)
        self.assertTrue(result["translation"])
        self.assertFalse(result["live_allowed"] or result["domain_verified"])
        for key in ("rid=0300", "fed91000", "dma=observe", "fed20000", "gsts=0x0", "translation=0",
                    "unmapped=1", "fenced=1", "domain_verified=0", "live_allowed=0"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                inventory(text.replace(key, key[:-1]+"1" if not key.endswith("1") else key[:-1]+"0", 1),
                          RELEASE, require_isolation=True)
        with self.assertRaises(ValueError):
            inventory(text.replace("dma=observe", "dma=observe srvros.bcm43602-fw=start"), RELEASE)

    def test_native_control_rehearsal(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-control.txt"
        records = fixture.read_text().splitlines()
        text = self.ring_log(records).replace("fw=rings", "fw=control")
        result = inventory(text, RELEASE, require_control=True)
        self.assertEqual(result["control"], dict(pages=4, published=False, withdrawn=True, scrubbed=True, freed=True))
        self.assertFalse(result["messaging"]["bus_master"])
        for i in (6, 10):
            with self.subTest(missing=i), self.assertRaises(ValueError):
                inventory(text.replace(records[i], ""), RELEASE, require_control=True)
        for key in ("echo=1", "withdrawn=1", "published=0", "intact=1", "scrubbed=1", "freed=1",
                    "fw=control", "submissions=42", "ack=1", "269bc0"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                inventory(text.replace(key, key[:-1]+"3"), RELEASE, require_control=True)

    def test_native_ring_exchange(self):
        fixture = Path(__file__).with_name("fixtures") / "bcm43602-pro121-rings.txt"
        text = self.ring_log(fixture.read_text().splitlines())
        result = inventory(text, RELEASE, require_rings=True)["messaging"]
        self.assertEqual((result["submissions"], result["flow_slots"], result["completions"]), (42, 40, 3))
        self.assertEqual([q["descriptor"] for q in result["queues"]],
                         ["0x269bc0", "0x269bd0", "0x269be0", "0x269bf0", "0x269c00"])
        self.assertEqual(result["queues"][-1]["read_index"], "0x269ff4")
        self.assertFalse(result["bus_master"])
        self.assertTrue(result["shutdown_ack"])
        self.assertEqual(result["polls"], 1)

    def test_ring_exchange(self):
        # Synthetic v5 queues and mailbox exchange between physical startup and teardown records.
        records = ["bcm43602-msg: table=0x235000 sw=0x240000 sr=0x241000 cw=0x242000 cr=0x243000 submissions=42",
                   *(f"bcm43602-queue: id={i} tag=0x0 geometry=0x0 write=0 read=0" for i in range(5)),
                   "bcm43602-msg: before_tx=0x0 before_rx=0x0",
                   "bcm43602-msg: polls=2 tx=0x0 rx=0x1 ack=1",
                   "bcm43602-msg: bound=1 shutdown_ack=1 fenced=1"]
        text = self.ring_log(records)
        result = inventory(text, RELEASE, require_rings=True)["messaging"]
        self.assertEqual(result["flow_slots"], 40)
        self.assertEqual(result["queues"][4]["read_index"], "0x243008")
        for old, new in [("fw=rings", "fw=start"), ("id=2", "id=3"), ("read=0", "read=1"),
                         ("sw=0x240000", "sw=0x241000"), ("sr=0x241000", "sr=0x269ff8"),
                         ("submissions=42", "submissions=1"), ("before_rx=0x0", "before_rx=0x1"),
                         ("rx=0x1 ack=1", "rx=0x3 ack=1"), ("shutdown_ack=1", "shutdown_ack=0"),
                         ("polls=2 tx", "polls=101 tx"), ("fenced=1", "fenced=0"), ("bcm43602-fw: phase=7", "missing teardown")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                inventory(text.replace(old, new), RELEASE, require_rings=True)
