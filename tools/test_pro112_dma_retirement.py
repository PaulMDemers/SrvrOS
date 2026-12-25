"""Offline comparisons use synthetic PCI inventories and screen transcripts."""
from copy import deepcopy
import unittest

import pro112_dma_retirement as dma
import pro112_peer_release as release
import test_pro112_peer_release as peers
from test_pro112_usb_dma import DMA_SCREEN


class RetirementTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        peers.PeerRelease.setUpClass()

    def pair(self):
        fixture = peers.PeerRelease()
        report, paths, screen = fixture.terminal()
        obs = fixture.native
        raw = [[28, 0x41000000], [0, 16], [12, 0xd20080], [8, 0x20660462], [12, 0xd20080],
               [20, 0], [16, 0xf010da], [20, 0], [36, 0], [32, 0x200000], [36, 0], [28, 0x41000000]]
        obs["unit"] = "0xfed91000"
        obs["sample"].update(raw_samples=[raw, deepcopy(raw)], include_all=dma.translation(raw)[0])
        run = dict(prior_boot_id=fixture.before["boot"], workspace_uuid="12345678",
                   recovery_release="fallback", recovery_manifest_sha256="abc", release="stop")
        report["terminal"] = release.after_stop(report, paths, obs, screen)
        stop = dict(report=report, observation=obs, run=run, before=fixture.before, after=fixture.after)
        current = deepcopy(stop)
        current["run"].update(prior_boot_id=fixture.after["boot"], release="dma")
        current["before"] = deepcopy(fixture.after)
        current["after"] = peers.snapshot(3)
        second = current["observation"]
        second["usb_dma"] = dict(planned=True)
        second["sample"]["session"] = second["sample"]["session"].replace("1-00", "2-00")
        current["report"]["terminal"] = release.after_stop(current["report"], paths, second,
                                                          DMA_SCREEN.replace("1-00", "2-00"))
        return stop, current

    def test_read_and_write_capabilities_without_completion(self):
        stop, current = self.pair()
        paired = dma.compare(stop, current)
        self.assertEqual((paired["active_before"], paired["active_after"]), (15, 14))
        self.assertEqual(paired["bus_master_disabled"], [release.USB])
        self.assertTrue(paired["read_drain_supported"] and paired["write_drain_supported"])
        for key in ("queued_invalidation_enabled_at_samples", "drain_completion_observed",
                    "native_takeover_authorized", "continuous_isolation_proven", "memory_reuse_authorized"):
            self.assertIs(paired[key], False)

    def test_reject_later_inventory_profile(self):
        stop, current = self.pair()
        current["observation"]["drain_check"] = {}
        with self.assertRaises(ValueError):
            dma.compare(stop, current)

    def test_unmatched_runs(self):
        for fault in ("boot", "loop", "recovery", "session", "group", "pci", "plan", "master", "peer"):
            stop, current = self.pair()
            terminal = current["report"]["terminal"]
            if fault == "boot":
                current["before"]["boot"] = "different"
            elif fault == "loop":
                current["after"]["boot"] = stop["before"]["boot"]
            elif fault == "recovery":
                current["run"]["recovery_manifest_sha256"] = "changed"
            elif fault == "session":
                terminal["witness"]["session"] = stop["report"]["terminal"]["witness"]["session"]
            elif fault == "group":
                terminal["ubuntu_groups"].pop()
            elif fault == "pci":
                del current["observation"]["census"]["phases"][2]["devices"][release.SATA]
            elif fault == "plan":
                current["observation"]["usb_plan"]["published"] = True
            elif fault == "master":
                terminal["masters_after_usb_fence"].remove(release.SATA)
            else:
                current["report"]["requesters"][release.CARD]["released"] = True
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                dma.compare(stop, current)

    def test_changed_samples(self):
        for fault in ("unit", "torn", "status", "queue", "root", "capability"):
            stop, current = self.pair()
            obs = current["observation"]
            sample = obs["sample"]
            if fault == "unit":
                obs["unit"] = "0xfed90000"
            elif fault == "torn":
                sample["raw_samples"][1][4][1] ^= 1
            elif fault == "status":
                sample["include_all"]["sampled_status"]["translation_enabled"] = True
            else:
                for row in sample["raw_samples"]:
                    if fault == "queue":
                        row[0][1] = row[11][1] = 0x45000000
                    elif fault == "capability":
                        row[2][1] = row[4][1] = 0x920080
                    else:
                        row[9][1] += 4096
                if fault != "capability":
                    sample["include_all"] = dma.translation(sample["raw_samples"][0])[0]
            with self.subTest(fault=fault), self.assertRaises(ValueError):
                dma.compare(stop, current)
