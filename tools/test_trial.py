#!/usr/bin/env python3
import hashlib
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

CLI = Path(__file__).with_name("trial")
loader = SourceFileLoader("trial", str(CLI))
trial = module_from_spec(spec_from_loader(loader.name, loader))
loader.exec_module(trial)

RELEASE = "1234567890abcdef"
SESSION = "session-0123456789abcdef-00"
OTHER = "session-0123456789abcdef-01"
VOLUME = "ABCD-0123"


def write_json(path, obj):
    path.write_text(json.dumps(obj))


def framed(name, body, limit=65536, stamp=100):
    footer = f"workspace-log: snapshot={name} monotonic_us={stamp} total_before={len(body)} tail_limit={limit}\n"
    return (body + footer.encode())[-limit:]


class TrialTest(unittest.TestCase):
    def test_pci_prep(self):
        row = b"ap-pci-prep: v=1 begin_us=900000 end_us=979999 complete=1"

        def parse(a, b=None):
            return trial.air71_pci_prep_result({"boot.log": a, "exit.log": a if b is None else b})

        self.assertEqual(parse(row)["duration_us"], 79999)
        self.assertFalse(parse(row[:-1] + b"0")["complete"])
        for bad in (b"", row+b"\n"+row, row.replace(b"900000", b"920000"),
                    row.replace(b"979999", b"980000"), row.replace(b"979999", b"899999")):
            with self.assertRaises(ValueError):
                parse(bad)
        with self.assertRaises(ValueError):
            parse(row, row[:-1]+b"0")

    def test_rtc_readiness(self):
        rows = [f"ap-ready: v=1 stage={stage} timed=1 age_us=399999 failed=none value=0"
                for stage in ("blitter", "vcs1", "wait")]

        def parse(lines):
            return trial.air71_ready_result(dict.fromkeys(("boot.log", "exit.log"), "\n".join(lines).encode()))

        self.assertTrue(parse(rows)["admitted"])
        self.assertFalse(parse(rows[:2])["admitted"])
        expired = "ap-ready: v=1 stage=wait timed=1 age_us=400000 failed=age_us value=400000"
        self.assertEqual(parse(rows[:2] + [expired])["points"][-1]["failed"], "age_us")
        early = "ap-ready: v=1 stage=blitter timed=0 age_us=0 failed=rtc_irqs value=3"
        self.assertIsNone(parse([early])["points"][0]["age_us"])
        for bad in ([], rows[::-1], [early] + rows[1:], rows + rows, rows[:2] +
                    [rows[-1].replace("399999", "400000")]):
            with self.assertRaises(ValueError):
                parse(bad)
        with self.assertRaises(ValueError):
            trial.air71_ready_result({"boot.log": rows[0].encode(), "exit.log": early.encode()})

    def test_air71_banner(self):
        line = ("intel-panel-banner: width=960 rows=32 writes=402 checked=402 "
                "max_line=779 max_us=230 restored=1 complete=1")
        self.assertEqual(trial.air71_motion_result([line], [line], 1, banner=True)["positions"], 401)
        for key in ("960", "32", "402", "restored=1", "complete=1"):
            bad = [line.replace(key, "0")]
            with self.subTest(key=key), self.assertRaises(ValueError):
                trial.air71_motion_result(bad, bad, 1, banner=True)
        with self.assertRaises(ValueError):
            trial.air71_motion_result([line], [line], 1)

    def test_air71_motion(self):
        line = "intel-panel-motion: writes=121 checked=121 max_line=775 max_us=120 restored=1 complete=1"
        self.assertEqual(trial.air71_motion_result([line]*2, [line]*2, 2)["positions"], 120)
        for old, new in (("775", "800"), ("775", "766"), ("120", "501"), ("checked=121", "checked=120"),
                         ("restored=1", "restored=0"), ("complete=1", "complete=0")):
            bad = [line.replace(old, new)]
            with self.subTest(old=old), self.assertRaises(ValueError):
                trial.air71_motion_result(bad, bad, 1)
        with self.assertRaises(ValueError):
            trial.air71_motion_result([line], [], 1)

    def test_air71_timing_and_links(self):
        block = [f"intel-panel-edge: index={i} frame={(2**32-2+i)%2**32} line=768 us={1000+i*16667}"
                 for i in range(5)]
        block.append("intel-panel-pcie: passes=2 index=25 storage_cap=0x26010 storage_ctl=0x810 writes=0")
        self.assertEqual(trial.air71_timing_result(block*2, block*2, 2)["periods_us"], [16667]*4)
        for old, new in (("line=768", "line=800"), ("frame=0", "frame=1"), ("us=1000", "us=9000"),
                         ("passes=2", "passes=1"), ("0x26010", "0x26110"), ("0x810", "0x1000810")):
            bad = [line.replace(old, new) for line in block]
            with self.subTest(old=old), self.assertRaises(ValueError):
                trial.air71_timing_result(bad, bad, 1)
        with self.assertRaises(ValueError):
            trial.air71_timing_result(block*2, block, 2)

    def test_air71_private_frame(self):
        row = ("intel-panel-frame: geometry=1 reason=0 width=1366 height=768 stride=5632 "
               "copied=1184 flushed=1184 verified=1184 digest=0x838140d40161c1a5 rechecked=1184 "
               "repeat=0x838140d40161c1a5 complete=1 gpu_maps=0 flip=0")
        self.assertTrue(trial.air71_frame_result([row]*2, [row]*2, 2)["verified_twice"])
        for old, new in (("stride=5632", "stride=6144"), ("1184", "1183"), ("gpu_maps=0", "gpu_maps=1"),
                         ("repeat=0x8", "repeat=0x9"), ("geometry=1", "geometry=0"), ("flip=0", "flip=1")):
            bad = row.replace(old, new)
            with self.subTest(old=old), self.assertRaises(ValueError):
                trial.air71_frame_result([bad], [bad], 1)
        with self.assertRaises(ValueError):
            trial.air71_frame_result([row]*2, [row], 2)

    def test_air71_peer_inventory(self):
        line = ("intel-panel-peers: passes=2 reads=52 index=25 id=0x00000000156a8086 "
                "storage=0x000000002001106b masters=0x0000000003fffffc hold_us=3000100 writes=0")
        self.assertEqual(trial.air71_peer_result([line]*2, [line]*2, 2)["hold_us"], 3000100)
        for old, new in (("2001106b", "a801144d"), ("3000100", "2999999"), ("reads=52", "reads=51"),
                         ("writes=0", "writes=1"), ("3fffffc", "7fffffc"), ("3fffffc", "3fffff8")):
            bad = line.replace(old, new)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                trial.air71_peer_result([bad], [bad], 1)
        with self.assertRaises(ValueError):
            trial.air71_peer_result([line]*2, [line], 2)

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.logs = self.root / "return-evidence/sessions"
        self.logs.mkdir(parents=True)
        self.run = dict(model="Fixture", source="unit-source", release=RELEASE, workspace_uuid=VOLUME,
                        prior_boot_id="old-boot", expected_receipts=["fixture:", "exit.log"])
        self.baseline = dict(uuid=VOLUME, sessions=[], files={})
        write_json(self.root / "run.json", self.run)
        write_json(self.root / "workspace-before.json", self.baseline)

    def session(self, name=SESSION, release=RELEASE):
        folder = self.logs / name
        folder.mkdir()
        (folder / "boot.log").write_bytes(f"cmdline: srvros.desktop-release={release}\n".encode())
        (folder / "exit.log").write_bytes(framed("exit.log", b"fixture: complete\n"))
        return folder

    def report(self):
        return trial.collect(self.root, True)

    def test_air71_samples_require_more_than_receipt_prefixes(self):
        folder = self.session()
        self.run.update(model="MacBookAir7,1",
                        profile="ram-usb-v1-air71-battery-laptop-probe-abcd0123-auto-return",
                        expected_receipts=["battery-native:", "battery:", "battery-capture:", "exit.log"])
        write_json(self.root / "run.json", self.run)
        body = (b"battery-native: REFUSED check=pci-gpu\n"
                b"battery: REFUSED platform/resource ownership preflight\n"
                b"battery-capture: returned=yes clean=NO; physical accuracy NOT_TESTED\n")
        (folder / "exit.log").write_bytes(framed("exit.log", body))
        report, data, complete = self.report()
        self.assertTrue(all(report["observed_receipts"].values()))
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertIsNone(report["air71_battery"])
        self.assertFalse(complete)

    def test_air71_smbus_require_more_than_receipt_prefixes(self):
        folder = self.session()
        self.run.update(model="MacBookAir7,1",
                        profile="ram-usb-v1-air71-smbus-laptop-probe-abcd0123-auto-return",
                        expected_receipts=["battery-native:", "battery:", "battery-smbus-capture:", "exit.log"])
        write_json(self.root / "run.json", self.run)
        body = (b"battery-native: REFUSED check=pci-gpu\n"
                b"battery: REFUSED platform/resource ownership preflight\n"
                b"battery-smbus-capture: returned=yes clean=NO; physical accuracy NOT_TESTED\n")
        (folder / "exit.log").write_bytes(framed("exit.log", body))
        report, data, complete = self.report()
        self.assertTrue(all(report["observed_receipts"].values()))
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertIsNone(report["air71_smbus"])
        self.assertFalse(complete)

    def test_air71_ac_require_more_than_receipt_prefixes(self):
        folder = self.session()
        self.run.update(model="MacBookAir7,1",
                        profile="ram-usb-v1-air71-ac-laptop-probe-abcd0123-auto-return",
                        expected_receipts=["battery-native:", "battery:", "battery-smbus-transitions-capture:", "exit.log"])
        write_json(self.root / "run.json", self.run)
        body = (b"battery-native: REFUSED check=pci-gpu\n"
                b"battery: REFUSED platform/resource ownership preflight\n"
                b"battery-smbus-transitions-capture: returned=yes clean=NO; physical accuracy NOT_TESTED\n")
        (folder / "exit.log").write_bytes(framed("exit.log", body))
        report, data, complete = self.report()
        self.assertTrue(all(report["observed_receipts"].values()))
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertIsNone(report["air71_ac"])
        self.assertFalse(complete)

    def test_air71_home_ac_panel_sequence(self):
        import struct
        from test_battery_home_desktop_records import transitions_fixture

        folder = self.session()
        shots = folder / "Screenshots"
        shots.mkdir()
        identity = ("battery-native: matched Air7,1 EC=0x62/0x66 SCI=9 GPE=0x4e "
                    "IGDM=0x8ad03190 mode=0; foreign GPE66/GPE72 retained\n")
        text = "laptop-capture: boot options=srvros.capture=battery-home-transitions\n" + transitions_fixture().decode()
        text = text.replace("0x62f", "0x189c").replace("0x62e", "0x189e").replace("queries=2100", "queries=2104")
        text = text.replace("battery-home-return:", identity+"battery-home-return:")
        text = text.replace("width=2 height=2", "width=1366 height=768").replace("tail_limit=65536", "tail_limit=524288")
        data = dict.fromkeys(("boot.log", "session-a.log", "session-b.log"), b"snapshot")
        data["exit.log"] = text.encode()
        raw = bytearray(54+1366*768*4)
        struct.pack_into("<2sI4xIIiiHHI", raw, 0, b"BM", len(raw), 54, 40, 1366, 768, 1, 32, 0)
        for i in range(3):
            self.assertIsNone(trial.monitor_evidence(folder, data, transitions=True))
            raw[54] = i
            (shots / f"Screen-{i}.bmp").write_bytes(raw)
        result = trial.monitor_evidence(folder, data, transitions=True)
        self.assertEqual([p["label"] for p in result["phases"]], ["AC · 86%", "86%", "AC · 86%"])
        with patch.object(trial.boot, "ROOT", self.root):
            saved = trial.save(dict(release=RELEASE, air71_home_ac=result), data)
        self.assertEqual(trial.monitor_evidence(saved, data, transitions=True), result)
        (shots / "Screen-0.bmp").write_bytes(raw)
        self.assertIsNone(trial.monitor_evidence(folder, data, transitions=True))

    def test_air71_monitor_saves_exact_panel_screenshot(self):
        import struct
        folder = self.session()
        name = "Screen-11-1.bmp"
        text = (f"deskd: screenshot captured path=/work/srvros-work/Screenshots/{name} width=1366 height=768\n"
                f"deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/{name}\n")
        data = dict.fromkeys(("boot.log", "session-a.log", "session-b.log"), b"snapshot")
        data["exit.log"] = text.encode()
        raw = bytearray(54+1366*768*4)
        struct.pack_into("<2sI4xIIiiHHI", raw, 0, b"BM", len(raw), 54, 40, 1366, 768, 1, 32, 0)
        shot = folder / "Screenshots" / name
        shot.parent.mkdir()
        with patch.object(trial.desktop, "air71_monitor_result", return_value={"last_generation": 76}):
            self.assertIsNone(trial.monitor_evidence(folder, data))
            shot.write_bytes(raw)
            result = trial.monitor_evidence(folder, data)
            self.assertEqual(result["screenshot"]["sha256"], hashlib.sha256(raw).hexdigest())
            with patch.object(trial.boot, "ROOT", self.root):
                saved = trial.save(dict(release=RELEASE, air71_monitor=result), data)
            self.assertEqual((saved / "Screenshots" / name).read_bytes(), raw)
            self.assertEqual(trial.monitor_evidence(saved, data), result)
            shot.write_bytes(raw[:-1])
            self.assertIsNone(trial.monitor_evidence(folder, data))

    def test_air71_monitor_require_more_than_receipt_prefixes(self):
        folder = self.session()
        self.run.update(model="MacBookAir7,1",
                        profile="ram-usb-v1-air71-monitor-laptop-probe-abcd0123-auto-return",
                        expected_receipts=["battery-native:", "battery:", "battery-home-desktop-capture:", "exit.log"])
        write_json(self.root / "run.json", self.run)
        body = (b"battery-native: REFUSED check=pci-gpu\n"
                b"battery: REFUSED platform/resource ownership preflight\n"
                b"battery-home-desktop-capture: returned=yes clean=NO; physical accuracy NOT_TESTED\n")
        (folder / "exit.log").write_bytes(framed("exit.log", body))
        report, data, complete = self.report()
        self.assertTrue(all(report["observed_receipts"].values()))
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertIsNone(report["air71_monitor"])
        self.assertFalse(complete)

    def test_air71_observer(self):
        import air_efi_trace as trace
        profile = trial.boot.AIR_OBSERVER + "laptop-probe-abcd0123-auto-return"
        command = trial.boot.limine_config(RELEASE, profile).split("cmdline: ")[1].splitlines()[0]
        header = "intel-handoff-check: stop=before-wake import=ready transport=uefi display=observed backing=1 window=1 wake=0 reset=0 flip=0"
        boot = ["cmdline: " + command, "intel-efi-exit: transferred=1 gpu_grant=0",
                "intel-efi-transport: via=uefi verified_pages=51", "intel-efi-boot: imported=1 backing=1",
                "intel-cache-summary: v=1 cpu_complete=1 native_pages=3 preserved=1 equal=1 queries=1 writes=0 candidate_mappings=0 authority=none",
                "intel-efi-layout: v=1 source=0x00000000055502ff stride=0x0000000000001600 offset=0x0000000000000000 matched=1",
                "intel-efi-scanout: v=1 first=0x000000008c001001 pages=1184", header]
        boot.extend(f"intel-efi-imported-slot: slot={11744+i} word=0x{0x8ede1001+4096*i:016x}" for i in range(7))
        seed = trace.seed(RELEASE)
        nonce = trace.decode(seed[trace.GRUB], seed[trace.PROBE], RELEASE)["nonce"]
        self.run.update(model="MacBookAir7,1", profile=profile, efi_trace_nonce=nonce)
        write_json(self.root / "run.json", self.run)
        env = seed[trace.GRUB].replace(b"prepared", b"loaded##")
        env = env.replace(b"loaded##\n", b"loaded\n##")
        (self.logs.parent / trace.GRUB).write_bytes(env)
        probe = bytearray(seed[trace.PROBE])
        for n, phase in enumerate(trace.STAGES, 1):
            value = dict(entered=10, locate=0x800000000000000e, capture=(2 << 32) | 6).get(phase, 0)
            probe[64*n:64*(n+1)] = f"{phase} {value:016x}\n".encode().ljust(64, b'\0')
        (self.logs.parent / trace.PROBE).write_bytes(probe)
        folder = self.session()
        (folder / "exit.log").write_bytes(framed("exit.log", f"fixture: complete\n{header}\nlaptop-capture: boot options={command}\nlaptop-capture: completed=yes\n".encode()))
        payload = "\n".join(boot)
        (folder / "boot.log").write_text(payload)
        report, _, ok = self.report()
        self.assertTrue(ok, report)
        locate = trace.STAGES.index("locate") + 1
        probe[64*locate:64*(locate+1)] = b"locate 0000000000000000\n".ljust(64, b'\0')
        (self.logs.parent / trace.PROBE).write_bytes(probe)
        self.assertFalse(self.report()[2])
        (folder / "boot.log").write_text(payload.replace("uefi", "acpi"))
        (folder / "exit.log").write_bytes((folder / "exit.log").read_bytes().replace(b"uefi", b"acpi"))
        self.assertTrue(self.report()[2])
        (folder / "exit.log").write_bytes((folder / "exit.log").read_bytes().replace(b"acpi", b"uefi"))
        probe[64*locate:64*(locate+1)] = b"locate 800000000000000e\n".ljust(64, b'\0')
        (self.logs.parent / trace.PROBE).write_bytes(probe)
        for key in ("1184", "preserved=1", "wake=0", "slot=11744", "verified_pages=51", "matched=1", "wake=disabled"):
            (folder / "boot.log").write_text(payload.replace(key, "wrong"))
            with self.subTest(key=key):
                self.assertFalse(self.report()[2])
        (folder / "boot.log").write_text(payload)
        (self.logs.parent / trace.GRUB).write_bytes(trace.seed(RELEASE)[trace.GRUB])
        self.assertFalse(self.report()[2])

    def test_pro112_wlan_receipts(self):
        for label, suffix in (("pro112-wlan: baseline=", "complete attach=0 BAR_access=0"),
                              ("pro112-wlan: saving baseline", " and returning to Ubuntu")):
            line = (label + suffix).encode()
            for name, raw, expected in (("exit.log", line, True), ("boot.log", line, False),
                                        ("exit.log", line + b"0", False), ("exit.log", b"echo " + line, False),
                                        ("exit.log", (label + "review").encode(), False)):
                self.assertEqual(trial.observed_receipts([label], {name: raw})[label], expected)

    def test_pro112_panel_receipt(self):
        marker = "pro112-panel: ready=1"
        for line, expected in ((marker + " initial=505", True), (marker + "0", False),
                               ("pro112-panel: ready=0", False), ("echo " + marker, False)):
            self.assertEqual(trial.observed_receipts([marker], {"exit.log": line.encode()})[marker], expected)

    def test_versioned_receipt(self):
        marker = "intel-display-observe: v=1"
        for line, expected in (("intel-display-observe: v=1 status=observed", True),
                               ("intel-display-observe: v=10", False), ("echo " + marker, False)):
            self.assertEqual(trial.observed_receipts([marker], {"exit.log": line.encode()})[marker], expected)

    def test_air71_verified_snapshot_still_requires_display_observation(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-display-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        report, data, complete = self.report()
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertTrue(all(report["observed_receipts"].values()))
        self.assertFalse(complete)
        self.assertIn("command mismatch", report["intel_display"]["error"])
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": True}) as check:
            self.assertTrue(self.report()[2])
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=False, shadow=False, dma=False, window=False, handoff=False, gt=False, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_dma_requires_separate_verified_observation(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-dma-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            self.assertEqual(report["exit_snapshot"], "verified")
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=True, window=False, handoff=False, gt=False, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_window_checks_both_observations(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-window-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=False, gt=False, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_handoff_requires_window(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-handoff-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=False, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_gt_requires_handoff(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-gt-preflight-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_firmware_requires_gt(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-gt-firmware-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_hda_excludes_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-hda-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=False, engines=False, blitter=False, hda=True, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_hda_owner_excludes_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-hda-owner-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=False, engines=False, blitter=False, hda=False, hda_owner=True, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_hda_lease_excludes_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-hda-lease-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=True, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_readers_excludes_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-readers-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=True, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_wake_requires_firmware(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-wake-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_engines_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-engines-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_completion_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-completion-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_takeover_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-takeover-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_requester_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-requester-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=False, requester=True, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_prepare_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-engine-prepare-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_held_requester_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-held-requester-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_held_reset_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-held-reset-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=True, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_held_interval_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-held-interval-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=True, held_interval=True, rehold=False, joint=False, gpu_hold=False)

    def test_air71_gpu_hold_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-gpu-hold-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=True, held_interval=True, rehold=True, joint=True, gpu_hold=True)

    def test_air71_joint_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-joint-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=True, held_interval=True, rehold=True, joint=True, gpu_hold=False)

    def test_air71_rehold_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-rehold-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=True, prepare=True, requester=False, held_requester=True, ring_entry=False, held_reset=True, held_interval=True, rehold=True, joint=False, gpu_hold=False)

    def test_air71_ring_entry_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-ring-entry-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=True, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_reset_ready_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-reset-ready-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=True, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_bcs_reset_requires_wake(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-bcs-shutdown-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=True, reset_ready=False, shutdown=False, bcs_reset=True, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_blitter_requires_engines(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-blitter-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=True, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_air71_shutdown_requires_engines(self):
        self.run.update(model="MacBookAir7,1", profile="ram-usb-v1-intel-shutdown-laptop-probe-abcd0123-auto-return")
        write_json(self.root / "run.json", self.run)
        self.session()
        with patch("intel_display_capture.air71_trial_result", return_value={"observation_complete": False}) as check:
            report, data, complete = self.report()
            self.assertFalse(complete)
            check.assert_called_once_with(data, RELEASE, "abcd0123", backing=True, shadow=False, dma=False, window=True, handoff=True, gt=True, firmware=True, wake=True, engines=True, blitter=True, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=True, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False)

    def test_netgear_retirement_uses_only_matching_session_and_verified_exit(self):
        session = self.session()
        (session / "boot.log").write_bytes(
            f"cmdline: srvros.desktop-release={RELEASE} srvros.capture=wifi-rtl8822bu-desktop\n".encode())
        setup = (b"rtl8822bu-rx-queue: phase=pre-firmware request=32768 posted=4 pending=4 completed=0 "
                 b"first=0x1000 deq=0x1001 failed=0\n")
        stop = (b"rtl8822bu-rx-stop: deq=0x1031 oldest=0x1030 next=0x1030 pending=0 verified=1\n"
                b"rtl8822bu-rx-wrap: posted=129 completed=129 producer_laps=2 completed_laps=2 stopped=1\n")
        (session / "exit.log").write_bytes(framed("exit.log", stop))
        other = self.session(OTHER, "fedcba9876543210")
        (other / "session-b.log").write_bytes(framed("session-b.log", setup))
        key = "netgear_receive_retirement"
        self.assertEqual(self.report()[0][key]["reason"], "missing_queue_setup")

        (session / "session-b.log").write_bytes(framed("session-b.log", setup))
        self.assertEqual(self.report()[0][key], dict(verified=True, queue_sources=["session-b.log"],
                                                    posted=129, completed=129, pending=0, laps=2))

        (session / "session-a.log").write_bytes(framed("session-a.log", setup))
        self.assertEqual(self.report()[0][key]["queue_sources"], ["session-a.log", "session-b.log"])
        (session / "session-a.log").write_bytes(framed("session-a.log", setup.replace(b"0x10", b"0x20")))
        self.assertEqual(self.report()[0][key]["reason"], "conflicting_queue_setup")
        (session / "session-a.log").unlink()
        (session / "session-b.log").write_bytes(framed("session-b.log", setup + stop))
        (session / "exit.log").write_bytes(framed("exit.log", b"fixture: complete\n"))
        self.assertEqual(self.report()[0][key]["reason"], "missing_or_duplicate_exit_receipt")
        (session / "exit.log").write_bytes(framed("exit.log", stop + stop))
        self.assertEqual(self.report()[0][key]["reason"], "missing_or_duplicate_exit_receipt")
        (session / "exit.log").write_bytes(framed("exit.log", stop.replace(b"deq=0x1031", b"deq=0x1030")))
        self.assertEqual(self.report()[0][key]["reason"], "invalid_stop_cursor")
        (session / "exit.log").write_bytes(stop)
        self.assertEqual(self.report()[0][key]["reason"], "unverified_exit_snapshot")

    def test_netgear_retains_startup_queue_after_rolling_logs_wrap(self):
        session = self.session()
        (session / "boot.log").write_bytes(
            f"cmdline: srvros.desktop-release={RELEASE} srvros.capture=wifi-rtl8822bu-desktop\n".encode())
        original = (b"rtl8822bu-rx-queue: phase=pre-firmware request=32768 posted=4 pending=4 completed=0 "
                    b"first=0x1000 deq=0x1001 failed=0\n")
        retained = original.replace(b"phase=pre-firmware", b"phase=retained-pre-firmware")
        stop = (b"rtl8822bu-rx-stop: deq=0x1031 oldest=0x1030 next=0x1030 pending=0 verified=1\n"
                b"rtl8822bu-rx-wrap: posted=129 completed=129 producer_laps=2 completed_laps=2 stopped=1\n")
        key = "netgear_receive_retirement"
        (session / "session-b.log").write_bytes(framed("session-b.log", b"recent line\n" * 7000))
        (session / "exit.log").write_bytes(framed("exit.log", original + b"recent line\n" * 7000 + retained + stop))
        report, data, _ = self.report()
        self.assertNotIn(original, data["exit.log"])
        self.assertEqual(report[key], dict(verified=True, queue_sources=["exit.log"],
                                           posted=129, completed=129, pending=0, laps=2))
        (session / "session-b.log").write_bytes(framed("session-b.log", original.replace(b"0x10", b"0x20")))
        self.assertEqual(self.report()[0][key]["reason"], "conflicting_queue_setup")
        (session / "session-b.log").unlink()
        (session / "exit.log").write_bytes(framed("exit.log", retained + retained + stop))
        self.assertEqual(self.report()[0][key]["reason"], "duplicate_retained_queue_setup")
        (session / "exit.log").write_bytes(framed("exit.log", retained.replace(b"posted=4", b"posted=3") + stop))
        self.assertEqual(self.report()[0][key]["reason"], "invalid_queue_setup")

    def test_archive_cli_and_save(self):
        folder = self.session()
        result = subprocess.run([CLI, "collect", self.root, "--archive"], capture_output=True, check=True)
        report = json.loads(result.stdout)
        self.assertEqual(report["exit_snapshot"], "verified")
        self.assertTrue(all(report["observed_receipts"].values()))
        with patch.object(trial.boot, "ROOT", self.root / "host"):
            saved = trial.save(*self.report()[:2])
            self.assertEqual(saved.stat().st_mode & 0o777, 0o700)
            self.assertEqual((saved / "exit.log").read_bytes(), (folder / "exit.log").read_bytes())
            self.assertEqual(json.loads((saved / "return.json").read_text()), report)
            self.assertNotEqual(saved, trial.save(*self.report()[:2]))

    def test_partial_keeps_periodic_snapshot(self):
        folder = self.session()
        (folder / "exit.log").rename(folder / "session-a.log")
        report, data, complete = self.report()
        self.assertFalse(complete)
        self.assertEqual(report["exit_snapshot"], "missing")
        self.assertIn("session-a.log", data)
        self.assertFalse(report["observed_receipts"]["exit.log"])

    def test_ambiguous_and_unknown_sessions(self):
        self.session()
        folder = self.session(OTHER)
        self.assertEqual(self.report()[0]["session_match"]["status"], "ambiguous")
        (folder / "boot.log").unlink()
        self.assertEqual(self.report()[0]["session_match"]["unidentified"], [OTHER])
        self.assertEqual(self.report()[1], {})

    def test_preexisting_session_and_echoed_identity(self):
        self.session()
        self.baseline["sessions"] = [SESSION]
        write_json(self.root / "workspace-before.json", self.baseline)
        self.assertEqual(self.report()[0]["session_match"]["status"], "no_matching_session")
        folder = self.session(OTHER, "0000000000000001")
        with (folder / "boot.log").open("a") as out:
            out.write(f"srv> echo srvros.desktop-release={RELEASE}\n")
        self.assertEqual(self.report()[0]["session_match"]["other_releases"], [OTHER])
        self.assertFalse(self.report()[2])

    def test_rejects_wrong_uuid_result_and_links(self):
        folder = self.session()
        self.baseline["uuid"] = "1111-2222"
        write_json(self.root / "workspace-before.json", self.baseline)
        with self.assertRaisesRegex(ValueError, "UUID mismatch"):
            self.report()
        self.baseline["uuid"] = VOLUME
        write_json(self.root / "workspace-before.json", self.baseline)
        path = self.root / "return-evidence/result.json"
        write_json(path, dict(session=OTHER, release=RELEASE, source=self.run["source"]))
        with self.assertRaisesRegex(ValueError, "result identity mismatch"):
            self.report()
        path.unlink()
        (folder / "session-a.log").symlink_to(folder / "boot.log")
        with self.assertRaisesRegex(ValueError, "unsafe file"):
            self.report()

    def test_damaged_exit_and_missing_receipt(self):
        folder = self.session()
        path = folder / "exit.log"
        path.write_bytes(path.read_bytes()[2:])
        self.assertEqual(self.report()[0]["exit_snapshot"], "incomplete")
        path.write_bytes(framed("exit.log", b"fixture\n"))
        report, _, complete = self.report()
        self.assertFalse(complete)
        self.assertFalse(report["observed_receipts"]["fixture:"])

    def test_wrapped_exit_requires_exact_line_boundary_and_overlap(self):
        name = "session-a.log"
        earlier = framed(name, (b"a" * 126 + b"\n") * 450)
        receipt = b"workspace-log: durable snapshot=session-a.log monotonic_us=100\n"
        tail = framed("exit.log", earlier + receipt + b"new line\n" * 1500, stamp=200)
        raw = tail.split(b"\n", 1)[1]
        self.assertEqual(trial.exit_snapshot({name: earlier, "exit.log": raw}), "verified")
        for damaged in (raw[1:], raw.split(b"\n", 1)[1], b"x" + raw[1:],
                        raw.replace(b"durable", b"missing"), raw[:-1]):
            self.assertEqual(trial.exit_snapshot({name: earlier, "exit.log": damaged}), "incomplete")
        self.assertEqual(trial.exit_snapshot({"exit.log": raw}), "incomplete")

    def test_wrapped_gt_exit_requires_boot_evidence_and_exact_overlap(self):
        limit = 98304
        boot = framed("boot.log", b"intel-wake-summary: v=37 compiled=1\n"
                      b"intel-bootstrap-summary: v=12 state=2\n", limit)
        name = "session-b.log"
        earlier = framed(name, (b"a" * 126 + b"\n") * 900, limit)
        receipt = b"workspace-log: durable snapshot=session-b.log monotonic_us=100\n"
        # Preserve the original absolute offsets for a wrapped periodic file.
        body = (b"a" * 126 + b"\n") * 900 + earlier.splitlines(keepends=True)[-1]
        tail = framed("exit.log", body + receipt + b"new line\n" * 1500, limit, stamp=200)
        raw = tail.split(b"\n", 1)[1]
        data = {"boot.log": boot, name: earlier, "exit.log": raw}
        self.assertEqual(trial.exit_snapshot(data), "verified")
        for bad in (raw[1:], raw.split(b"\n", 1)[1], b"x" + raw[1:],
                    raw.replace(b"durable", b"missing"), raw[:-1]):
            self.assertEqual(trial.exit_snapshot({**data, "exit.log": bad}), "incomplete")
        for bad in ({"boot.log": b""}, {name: b""}, {name: earlier.replace(b"98304", b"65536")}):
            self.assertEqual(trial.exit_snapshot({**data, **bad}), "incomplete")

    def test_wrapped_snapshot_and_replug_continuation(self):
        self.assertEqual(trial.exit_snapshot({"exit.log": framed("exit.log", b"line\n"*100, 128)}), "verified")
        prefix = framed("session-a.log", b"test\n", trial.desktop.CAL5_LOG_BYTES)
        body = (f"workspace-log: durable snapshot=session-a.log monotonic_us=100\n"
                f"workspace-log: Wi-Fi replug continuation session-a.log bytes={len(prefix)}\n").encode()
        raw = framed("exit.log", prefix + body, trial.desktop.CAL5_LOG_BYTES)[len(prefix):]
        data = {"exit.log": raw, "session-a.log": prefix}
        self.assertEqual(trial.exit_snapshot(data), "verified_continuation")
        data["session-a.log"] = prefix[1:]
        self.assertEqual(trial.exit_snapshot(data), "incomplete")

    def test_recovery_requires_both_installed_and_archived_payloads(self):
        previous = "1122334455667788"
        archive = self.root / "recovery"
        self.run.update(recovery_release=previous, recovery_archive=str(archive))
        write_json(self.root / "state.json", dict(current=RELEASE, previous=previous))
        manifests = [{"release": previous}, {"release": previous}, {"release": previous}, {"release": RELEASE}]
        with patch.object(trial.boot, "BASE", self.root), patch.object(trial.boot, "verify", side_effect=manifests), \
             patch.object(Path, "read_text", return_value=""), patch.object(trial.host, "check_ubuntu_default"):
            self.assertEqual(trial.recovery_checks(self.run)["installed_recovery"], "verified")
            self.assertIn("differs", trial.recovery_checks(self.run)["installed_recovery"])
            write_json(self.root / "state.json", dict(current=previous, previous=RELEASE))
            self.assertIn("pair differs", trial.recovery_checks(self.run)["installed_recovery"])

    def test_live_volume_and_old_boot(self):
        self.session()
        work = self.root / "srvros-work"
        work.mkdir()
        self.logs.rename(work / "Logs")
        (work / ".workspace").write_bytes(b"SRVROS-WORKSPACE-V1 abcd0123\n")
        (work / "kept").write_bytes(b"proof")
        entry = {"sha256": hashlib.sha256(b"proof").hexdigest(), "size": 5}
        self.baseline["files"] = dict(kept=entry, changed=entry, missing=entry)
        (work / "changed").write_bytes(b"other")
        write_json(self.root / "workspace-before.json", self.baseline)
        with patch.object(trial.host, "volume_mount", return_value=self.root) as resolve, \
             patch.object(trial, "recovery_checks", return_value={"ubuntu_default": "verified"}), \
             patch.object(Path, "read_text", side_effect=["Fixture", "old-boot", "Fixture", "new-boot"]):
            with self.assertRaisesRegex(ValueError, "pre-trial"):
                trial.collect(self.root, False)
            report, _, complete = trial.collect(self.root, False)
            self.assertTrue(complete)
            resolve.assert_called_once_with("abcd0123")
            self.assertEqual(report["workspace_changes"], {"prior_files": 3, "changed": ["changed"], "missing": ["missing"]})


if __name__ == "__main__":
    unittest.main()
