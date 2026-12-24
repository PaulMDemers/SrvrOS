"""Join the native census fixture and two synthetic Ubuntu ownership snapshots."""
import unittest

import pro112_peer_release as release
import test_pro112_peer_hold as hold
from pro112_peer_hold import BUS_RANGES
from test_pro112_recovery_paths import evidence

BOOT = "00000000-0000-0000-0000-00000000000"


def snapshot(number):
    paths = evidence()
    boot = BOOT + str(number)
    routes = paths["routes"]
    paths["first"]["boot"] = paths["last"]["boot"] = paths["returned_boot"] = boot
    routes["route"]["ubuntu"]["boot"] = boot
    for sample in (routes["first"], routes["last"]):
        for index, name in enumerate(sorted(release.AUDIO)):
            dev = sample["devices"][name]
            dev["driver"] = "snd_hda_intel"
            irq = sample["irqs"][next(iter(dev["vectors"]))]
            irq["actions"] = "snd_hda_intel:card" + str((index+number)%2)
    headers = {n: [node["identity"], int(n in release.BRIDGES), release.PINS.get(n, 1),
                   0, node["command"].to_bytes(2, "little").hex(), "-"]
               for n, node in routes["route"]["ubuntu"]["devices"].items()}
    for name in release.BRIDGES:
        headers[name][5] = BUS_RANGES[name[5:]].to_bytes(3, "little").hex()
    return dict(boot=boot, headers=headers, paths=dict(evidence=paths, report=release.audit(paths)))


class PeerRelease(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        hold.PeerHoldTests.setUpClass()

    def prepare(self):
        self.before, self.after = snapshot(1), snapshot(2)
        case = hold.PeerHoldTests()
        self.native = dict(census=case.check(case.boot, case.final), fence=dict(held_until_exit_check=True),
                           usb_plan=dict(requester=release.USB, published=False, dma_granted=False,
                                         retained_pages=63, interrupt_entries=0))

    def check(self):
        return release.obligations(self.native, self.before, self.after, BOOT+"1", BOOT+"2")

    def test_refusal(self):
        self.prepare()
        report = self.check()
        self.assertEqual(len(report["requesters"]), 22)
        self.assertEqual(len(report["enabled_without_model"]), 14)
        self.assertEqual(len(report["enabled_without_pending_field"]), 4)
        self.assertEqual(report["ubuntu_message_allocations"], 37)
        self.assertEqual(report["requesters"][release.USB]["modeled_pages"], 63)
        self.assertFalse(report["native_takeover_authorized"])
        self.assertFalse(any(r["released"] for r in report["requesters"].values()))

    def test_bad_sources(self):
        for fault in ("boot", "bridge", "driver", "duplicate", "handler", "missing", "master", "grant", "log"):
            self.prepare()
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                if fault == "boot":
                    self.after["boot"] = BOOT+"1"
                elif fault == "bridge":
                    for snap in (self.before, self.after):
                        snap["headers"]["0000:00:1c.2"][5] = "000209"
                elif fault == "missing":
                    del self.after["headers"][release.SATA]
                elif fault == "master":
                    self.native["census"]["phases"][3]["devices"][release.SATA]["master"] = False
                elif fault == "grant":
                    self.native["usb_plan"]["dma_granted"] = True
                elif fault == "log":
                    self.native["usb_plan"]["requester"] = release.CARD
                else:
                    for key in ("first", "last"):
                        sample = self.after["paths"]["evidence"]["routes"][key]
                        for name in release.AUDIO:
                            dev = sample["devices"][name]
                            if fault == "driver":
                                dev["driver"] = "different"
                            else:
                                irq = sample["irqs"][next(iter(dev["vectors"]))]
                                irq["actions"] = "snd_hda_intel:card0" if fault == "duplicate" else "other"
                self.check()

    def terminal(self):
        from test_pro112_usb_stop import SCREEN

        self.prepare()
        passes = [dict(begin=t, slot_begin=t+1, slot_end=t+2, end=t+3, target_reads=12,
                       retirement_verified=True, claim_released=True) for t in (10, 20)]
        self.native.update(sample=dict(session="session-0000000000000001-00", passes=passes),
                           usb_stop=dict(planned=True, init_misses=dict(reads=0, writes=1, resolved=1, returned=1)),
                           usb_events=dict(snapshots=[{}, dict(events=186)]),
                           usb_idle=dict(logger_doorbells=150), dma_isolation="translation_disabled_at_samples")
        self.native["usb_plan"]["pinned_pages"] = 128
        self.native["fence"]["checked_us"] = [30, 40, 20040, 20060]
        return self.check(), self.after["paths"]["report"], SCREEN

    def test_terminal_still_held(self):
        report, paths, screen = self.terminal()
        result = release.after_stop(report, paths, self.native, screen)
        self.assertTrue(result["witness"]["halted"] and result["usb_bus_master_enabled"])
        self.assertEqual(result["usb_pages_pinned"], 128)
        self.assertEqual(result["last_remapper_read_to_first_fence_check_us"], 8)
        self.assertEqual(result["last_remapper_read_to_logged_exit_check_us"], 20038)
        for key in ("usb_dma_revocation_proven", "continuous_irq_proven",
                    "independent_recovery_proven", "native_takeover_authorized"):
            self.assertIs(result[key], False)
        groups = result["ubuntu_groups"]
        self.assertEqual(len(groups), 14)
        self.assertEqual(sorted(n for g in groups for n in g["members"]), sorted(release.IDENTITY))
        self.assertEqual(sum(len(g["native_masters"]) for g in groups), 15)
        self.assertFalse(any(g["released"] for g in groups))
        self.assertEqual(sum(g["ubuntu_allocations"] for g in groups), 37)
        self.assertEqual(sum(g["ubuntu_allocations_without_handler"] for g in groups), 21)
        for key, expected in (("ubuntu_and_efi", paths["ubuntu_and_efi"]),
                              ("evidence_workspace", [release.USB]),
                              ("wlan_path", [release.PORT, release.CARD])):
            self.assertEqual(sorted(n for g in groups if key in g["dependencies"]
                                    for n in g["members"]), sorted(expected))
        self.assertEqual(sum("shared_gsi18" in g["dependencies"] for g in groups), 2)

    def test_inconsistent_terminal(self):
        for fault in ("screen", "count", "member", "release", "clock", "messages", "remapper"):
            report, paths, screen = self.terminal()
            usb = report["requesters"][release.USB]
            if fault == "screen":
                screen = screen.replace("-00", "-01")
            elif fault == "count":
                paths["groups_with_msi_reservation"] -= 1
            elif fault == "member":
                usb["ubuntu"]["members"] = sorted([release.USB, release.SATA])
            elif fault == "release":
                usb["released"] = True
            elif fault == "clock":
                self.native["sample"]["passes"][1]["end"] = 31
            elif fault == "messages":
                report["ubuntu_message_allocations"] -= 1
            else:
                paths["recovery_controllers_on_same_remapper"] = False
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                release.after_stop(report, paths, self.native, screen)

    def test_post_halt_master_set(self):
        from test_pro112_usb_dma import DMA_SCREEN

        report, paths, old_screen = self.terminal()
        self.native["usb_dma"] = dict(planned=True)
        result = release.after_stop(report, paths, self.native, DMA_SCREEN)
        self.assertTrue(report["requesters"][release.USB]["native_master"])
        self.assertFalse(result["usb_bus_master_enabled"] or result["usb_dma_revocation_proven"])
        self.assertEqual(result["masters_after_usb_fence"], report["enabled_without_model"])
        self.assertIn(release.SATA, result["masters_after_usb_fence"])
        self.assertEqual(len(result["masters_after_usb_fence"]), 14)
        self.assertFalse(any(g["released"] for g in result["ubuntu_groups"]))
        with self.assertRaises(ValueError):
            release.after_stop(report, paths, self.native, old_screen)
        report["enabled_without_model"].remove(release.SATA)
        with self.assertRaises(ValueError):
            release.after_stop(report, paths, self.native, DMA_SCREEN)

    def test_post_fence_inventory_timing(self):
        from test_pro112_usb_dma import DMA_SCREEN

        report, paths, _ = self.terminal()
        self.native.update(usb_dma=dict(planned=True), usb_owner=dict(samples=[dict(us=20050)]),
                           drain_check=dict(context_command="0x2800000000000000", iotlb="0x1200000300000000",
                                            protected_memory_enable="0x0", register_writes=0,
                                            begin_us=20041, end_us=20048))
        result = release.after_stop(report, paths, self.native, DMA_SCREEN)
        self.assertNotIn("last_remapper_read_to_logged_exit_check_us", result)
        self.assertEqual(result["pre_fence_sample_to_first_check_us"], 8)
        self.assertEqual(result["pre_fence_sample_to_exit_check_us"], 20038)
        self.assertEqual(result["drain_inventory"]["end_to_usb_us"], 2)
        self.assertEqual(result["drain_inventory"]["end_to_exit_check_us"], 12)
        self.assertFalse(result["drain_inventory"]["drain_completion_observed"])
        self.assertFalse(result["retirement"]["outstanding_work_retired"])

    def test_retirement_scope(self):
        report, paths, _ = self.terminal()
        active = report["enabled_without_model"]
        state = release.retirement(report, paths, active)
        missing = state["active_without_pending_field"]
        self.assertEqual(missing, ["0000:00:00.0", "0000:00:16.0", "0000:00:1f.0"])
        self.assertEqual(sorted(missing + state["active_with_clear_pending_samples"]), active)
        self.assertEqual(sorted(active + state["disabled_still_held"]), sorted(release.IDENTITY))
        self.assertIn(release.USB, state["disabled_still_held"])
        self.assertEqual(state["recovery_dependencies"], [release.USB, "0000:00:1c.4", release.SATA])
        self.assertEqual(state["shared_interrupt_dependencies"],
                         sorted([release.PORT, release.CARD, release.SMBUS, "0000:00:1f.0"]))
        for key in ("outstanding_work_retired", "reset_authorized", "memory_reuse_authorized"):
            self.assertIs(state[key], False)

    def test_inconsistent_retirement(self):
        for fault in ("sibling", "pending", "reset", "route", "recovery", "duplicate", "retired"):
            report, paths, _ = self.terminal()
            active = report["enabled_without_model"]
            if fault == "sibling":
                report["requesters"]["0000:00:1f.0"]["released"] = True
            elif fault == "pending":
                report["requesters"][release.SATA]["native_pending_field"] = False
            elif fault == "reset":
                report["requesters"][release.USB]["ubuntu"]["reset"] = ["flr"]
            elif fault == "route":
                report["shared_gsi18"].remove(release.SMBUS)
            elif fault == "recovery":
                paths["ubuntu_and_efi"].pop()
            elif fault == "duplicate":
                active.append(release.SATA)
            else:
                paths["outstanding_work_retired"] = True
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                release.retirement(report, paths, active)
