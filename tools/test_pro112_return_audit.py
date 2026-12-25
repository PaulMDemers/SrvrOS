from copy import deepcopy
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import pro112_return_audit as audit
from test_pro112_reset_audit import record


def native():
    row = record("session-0000000000000001-00")
    row["fence"]["checked_us"] = [301658, 301745, 321852, 2530397]
    row["sample"]["passes"] = [dict(begin=b, slot_begin=s, slot_end=t, end=e,
                                    target_reads=12, retirement_verified=True, claim_released=True)
                               for b, s, t, e in [(154965, 221844, 222878, 228383),
                                                   (228383, 294798, 295833, 301309)]]
    return row


class ReturnAudit(unittest.TestCase):
    def test_sample_clock(self):
        self.assertEqual(audit.timing(native()), (5825, 2234564))
        for i, key, val in [(0, "slot_begin", None), (1, "begin", 228382), (1, "slot_end", 301310),
                            (1, "end", 301659), (0, "target_reads", 11), (1, "claim_released", False),
                            (0, "retirement_verified", False)]:
            row = native()
            row["sample"]["passes"][i][key] = val
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit.timing(row)

    def setUp(self):
        self.before = dict(boot_id="00000000-0000-0000-0000-000000000001", status="0x810", state=dict(
            board="Mac-3CBD00234E554E41", bridge="0000:00:1c.2", driver="bcma-pci-bridge",
            identity="0x43a014e4", subsystem="0x134106b", revision_class="0x2800003",
            bars=["0xa0600004", "0x0", "0xa0400004", "0x0"], command="0x6", power="D0",
            cores=[["0x812", "0x2A"], ["0x81A", "0x11"], ["0x83E", "0x02"]], width="1",
            speed="2.5 GT/s PCIe", iommu="fed91000", group_type="DMA-FQ", members=["0000:02:00.0"]))
        self.after = dict(deepcopy(self.before), boot_id="00000000-0000-0000-0000-000000000002",
                          recovered=True, differences={})
        self.run = dict(prior_boot_id=self.before["boot_id"], model="MacBookPro11,2",
                        release="a"*16, source="b"*40, workspace_uuid="12345678")
        fields = {"0x4": "0x8100006", "0x80": "0x18001000", "0x70": "0x18101000", "0x74": "0x0",
                  "0x78": "0x0", "0x84": "0x0", "0xb4": "0x123c1f"}
        self.baseline = dict(boot=self.before["boot_id"], first=fields, second=fields)
        self.service = dict(passed=True, boot=self.after["boot_id"], release=self.run["release"],
                            grub_unchanged=True, ubuntu_default_verified=True, firmware_order="BootOrder: 0000,0080",
                            boot_next=None, next_entry=None, exfat="clean", first=fields, second=fields)

    def test_service_is_separate(self):
        def check(service):
            return audit.ubuntu(self.run, self.before, self.after, self.baseline, service)

        self.assertEqual(check(self.service), "matched")
        self.assertEqual(check(None), "missing")
        self.assertEqual(check(dict(passed=False)), "failed")
        for key, value in (("release", "c"*16), ("boot", self.before["boot_id"]), ("grub_unchanged", False),
                           ("boot_next", "0001"), ("next_entry", "srvros-current"), ("exfat", "dirty"),
                           ("second", {}), ("ubuntu_default_verified", False)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                check(dict(self.service, **{key: value}))
        self.after["state"]["members"].append("0000:02:00.1")
        with self.assertRaises(ValueError):
            check(None)

    @patch.object(audit.pro112_fence, "verify")
    def test_archive(self, verify):
        row = verify.return_value = native()
        session = row["sample"]["session"]
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            logs = d / "return-evidence" / "sessions" / session
            logs.mkdir(parents=True)
            snapshots = {}
            for name in ("boot.log", "exit.log", "window.log", "ecam.log"):
                raw = name.encode()
                (logs / name).write_bytes(raw)
                snapshots[name] = dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest())
            live = dict(self.run, mode="live", changed_host_boot=True, session=session,
                        session_match=dict(matches=[session]), exit_snapshot="verified", snapshots=snapshots,
                        workspace_changes=dict(missing=[], changed=[]), recovery=dict(installed_recovery="verified"))
            for name, data in (("run", self.run), ("live", live), ("replay", dict(live, mode="archive")),
                               ("ubuntu-before", self.before), ("ubuntu-after", self.after)):
                (d / (name + ".json")).write_text(json.dumps(data))
            result = audit.audit([d])
            self.assertEqual(result["service_receipts"], {"missing": 1})
            self.assertFalse(result["post_fence_remapper_observed"] or result["independent_reset_observed"])
            with self.assertRaisesRegex(ValueError, "repeated native session"):
                audit.audit([d, d])
            self.assertNotIn("route_holds", result)
            for name in ("live", "replay"):
                path = d / (name+".json")
                original = path.read_bytes()
                duplicated = json.loads(original)
                del duplicated["session"]
                duplicated["session_match"] = dict(status="ambiguous", matches=[session, "session-0000000000000002-00"])
                path.write_text(json.dumps(duplicated))
                with self.assertRaisesRegex(ValueError, "ambiguous native session"):
                    audit.return_evidence(d)
                path.write_bytes(original)
            (d / "run.json").write_text(json.dumps(dict(self.run, expected_receipts=["pro112-route:"])))
            with self.assertRaisesRegex(ValueError, "missing route diagnostic"):
                audit.audit([d])
            (d / "run.json").write_text(json.dumps(self.run))
            (logs / "boot.log").write_bytes(b"exit.log")
            with self.assertRaisesRegex(ValueError, "changed archived"):
                audit.audit([d])

    def test_inventory_return(self):
        for profile in ("vtdstate", "census", "peerhold", "usbplan", "usbspan", "irqquiet", "usbevents", "usbidle", "usbowner", "usbstop", "usbdma", "draincheck", "fwmap"):
            with self.subTest(profile=profile):
                self.check_inventory_return(profile)

    def check_inventory_return(self, profile):
        from functools import partial
        from pro112_vtd_state import MARKERS, verify_return
        import pro112_peer_hold
        census = profile == "census"
        other = partial(verify_return, census=not census)
        check = partial(verify_return, census=census)
        expected = dict(sample=True, vtd_state=True, census=census)
        target = "pro112_peer.verify"
        if census:
            from pro112_census import MARKERS
        elif profile == "fwmap":
            import pro112_fwmap
            import pro112_drain_check
            MARKERS = pro112_fwmap.MARKERS
            check = pro112_fwmap.verify_return
            other = pro112_drain_check.verify_return
            target = "pro112_fwmap.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True, usbowner=True,
                            usbstop=True, usbdma=True, draincheck=True, fwmap=True)
        elif profile == "draincheck":
            import pro112_drain_check
            import pro112_usb_dma
            MARKERS = pro112_drain_check.MARKERS
            check = pro112_drain_check.verify_return
            other = pro112_usb_dma.verify_return
            target = "pro112_drain_check.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True, usbowner=True,
                            usbstop=True, usbdma=True, draincheck=True)
        elif profile == "usbdma":
            import pro112_usb_stop
            import pro112_usb_dma
            MARKERS = pro112_usb_dma.MARKERS
            check = pro112_usb_dma.verify_return
            other = pro112_usb_stop.verify_return
            target = "pro112_usb_dma.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True, usbowner=True,
                            usbstop=True, usbdma=True)
        elif profile == "usbstop":
            import pro112_usb_owner
            import pro112_usb_stop
            MARKERS = pro112_usb_stop.MARKERS
            check = pro112_usb_stop.verify_return
            other = pro112_usb_owner.verify_return
            target = "pro112_usb_stop.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True, usbowner=True, usbstop=True)
        elif profile == "usbowner":
            import pro112_usb_idle
            import pro112_usb_owner
            MARKERS = pro112_usb_owner.MARKERS
            check = pro112_usb_owner.verify_return
            other = pro112_usb_idle.verify_return
            target = "pro112_usb_owner.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True, usbowner=True)
        elif profile == "usbidle":
            import pro112_usb_events
            import pro112_usb_idle
            MARKERS = pro112_usb_idle.MARKERS
            check = pro112_usb_idle.verify_return
            other = pro112_usb_events.verify_return
            target = "pro112_usb_idle.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True,
                            irqquiet=True, usbevents=True, usbidle=True)
        elif profile == "usbevents":
            import pro112_usb_events
            import pro112_irq_quiet
            MARKERS = pro112_usb_events.MARKERS
            check = pro112_usb_events.verify_return
            other = pro112_irq_quiet.verify_return
            target = "pro112_usb_events.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True, usbevents=True)
        elif profile == "irqquiet":
            import pro112_irq_quiet
            import pro112_usb_span
            MARKERS = pro112_irq_quiet.MARKERS
            check = pro112_irq_quiet.verify_return
            other = pro112_usb_span.verify_return
            target = "pro112_irq_quiet.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True)
        elif profile == "usbspan":
            import pro112_usb_plan
            import pro112_usb_span
            MARKERS = pro112_usb_span.MARKERS
            check = pro112_usb_span.verify_return
            other = pro112_usb_plan.verify_return
            target = "pro112_usb_span.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True, usbspan=True)
        elif profile == "usbplan":
            import pro112_usb_plan
            MARKERS = pro112_usb_plan.MARKERS
            check = pro112_usb_plan.verify_return
            other = pro112_peer_hold.verify_return
            target = "pro112_usb_plan.verify"
            expected = dict(sample=True, peerhold=True, usbplan=True)
        elif profile == "peerhold":
            MARKERS = pro112_peer_hold.MARKERS
            check = pro112_peer_hold.verify_return
            target = "pro112_peer_hold.verify"
            expected = dict(sample=True, peerhold=True)
        session = native()["sample"]["session"]
        run = dict(self.run, phase="verified_installed_unarmed", ubuntu_default_verified=True,
                   firmware_order="BootOrder: 0000,0080", next_entry=None, boot_next=None,
                   recovery_release="e"*16, qualification_manifest_sha256="a"*64, transition="reboot",
                   qualification_source=self.run["source"], recovery_manifest_sha256="e"*64,
                   expected_receipts=list(MARKERS))
        manifest = dict(git_dirty=False, git_head=run["source"],
                        config_version="ram-usb-v1-retina-desktop-12345678")
        with tempfile.TemporaryDirectory() as tmp, patch(target, return_value=dict(sample=dict(session=session))) as peer, \
                patch("hardware_boot.verify_files", return_value=manifest), \
                patch("hardware_boot.digest", side_effect=lambda p: p.parent.name * 4):
            d = Path(tmp)
            logs = d / "return-evidence" / "sessions" / session
            logs.mkdir(parents=True)
            (d / "ubuntu-pair.txt").write_bytes((Path(__file__).parent / "fixtures" /
                                                "pro112-ubuntu-pci-pair.txt").read_bytes())
            snapshots = {}
            for name in ("boot.log", "exit.log", "window.log", "ecam.log"):
                raw = ("\n".join(k for k in MARKERS if k.endswith(":")) +
                       "\npro112-wlan: baseline=complete attach=0 BAR_access=0\n"
                       "pro112-wlan: saving baseline and returning to Ubuntu\n").encode()
                (logs / name).write_bytes(raw)
                snapshots[name] = dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest())
            live = dict(run, mode="live", changed_host_boot=True, session=session,
                        session_match=dict(matches=[session]), exit_snapshot="verified", snapshots=snapshots,
                        observed_receipts=dict.fromkeys(MARKERS, True), workspace_changes=dict(missing=[], changed=[]),
                        recovery=dict(installed_recovery="verified"))
            for name, data in (("run", run), ("live", live), ("replay", dict(live, mode="archive")),
                               ("ubuntu-before", self.before), ("ubuntu-after", self.after),
                               ("linux-before", self.baseline), ("host-return", self.service)):
                (d / (name + ".json")).write_text(json.dumps(data))
            result = check(d, d)
            peer.assert_called_once_with(logs, **expected)
            with self.assertRaisesRegex(ValueError, "wrong inventory receipt set"):
                other(d, d)
            self.assertEqual(result["payloads"]["complete_marker_sets"], 1)
            self.assertEqual(result["ubuntu_service"], "matched")
            for key, value in (("transition", "cold"), ("expected_receipts", [*MARKERS, "pro112-fence:"]),
                               ("expected_receipts", MARKERS[:-1])):
                (d / "run.json").write_text(json.dumps(dict(run, **{key: value})))
                with self.subTest(key=key), self.assertRaises(ValueError):
                    check(d, d)
            (d / "run.json").write_text(json.dumps(run))
            (d / "host-return.json").unlink()
            with self.assertRaisesRegex(ValueError, "unverified warm return"):
                check(d, d)

    def test_archive_payloads_and_missing_markers(self):
        history = audit.PayloadAudit(Path("fixtures"))
        recovery = "e"*16
        run = dict(self.run, phase="verified_installed_unarmed", ubuntu_default_verified=True,
                   firmware_order="BootOrder: 0000,0080", next_entry=None, boot_next=None,
                   recovery_release=recovery, qualification_manifest_sha256="a"*64,
                   qualification_source=self.run["source"], recovery_manifest_sha256="e"*64,
                   expected_receipts=["exit.log", "pro112-fence:", "pro112-fence-end:", "pro112-ccinfo:"])
        manifest = dict(git_dirty=False, git_head=run["source"],
                        config_version="ram-usb-v1-retina-desktop-12345678")
        data = {"exit.log": b"pro112-fence: writes=1\npro112-fence-end: held=1\n"}
        receipts = {k: k != "pro112-ccinfo:" for k in run["expected_receipts"]}
        returned = self.after["boot_id"]

        def record(candidate=run, end=returned, live=receipts, replay=receipts):
            history.record(candidate, end, data, live, replay)

        with patch.object(history.boot, "verify_files", return_value=manifest) as files, patch.object(
                history.boot, "digest", side_effect=lambda p: p.parent.name * 4):
            for key, value in (("release", "../bad"), ("recovery_release", run["release"]),
                               ("workspace_uuid", "12345679"), ("qualification_source", "f"*40),
                               ("qualification_manifest_sha256", "b"*64), ("recovery_manifest_sha256", "d"*64),
                               ("next_entry", "once"), ("boot_next", "0001"), ("ubuntu_default_verified", False),
                               ("phase", "unknown"), ("expected_receipts", ["exit.log"])):
                with self.subTest(key=key), self.assertRaises(ValueError):
                    record(dict(run, **{key: value}))
            for changed in ({}, dict(receipts, **{"pro112-ccinfo:": True}), {**receipts, "exit.log": 1}):
                with self.assertRaisesRegex(ValueError, "receipt results"):
                    record(live=changed)
                with self.assertRaisesRegex(ValueError, "receipt results"):
                    record(replay=changed)
            record()
            self.assertEqual(history.report()["incomplete"], [dict(release=run["release"], missing=["pro112-ccinfo:"])])
            second = dict(run, prior_boot_id=returned)
            third = returned[:-1] + "3"
            for candidate, end in ((run, third), (second, returned)):
                with self.assertRaisesRegex(ValueError, "reused Ubuntu"):
                    record(candidate, end)
            data["exit.log"] += b"pro112-ccinfo: pass=0\n"
            complete = dict.fromkeys(receipts, True)
            record(second, third, complete, complete)
            self.assertEqual(files.call_count, 2)
            self.assertEqual(history.report()["complete_marker_sets"], 1)
            self.assertEqual(history.report()["returns"], 2)
