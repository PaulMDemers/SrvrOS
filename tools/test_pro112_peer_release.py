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
