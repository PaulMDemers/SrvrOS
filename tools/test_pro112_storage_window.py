"""Offline synthetic counters and DMAR scopes. No access to devices."""
from copy import deepcopy
import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import pro112_storage_window as window
from test_pro112_recovery_paths import evidence


def fixture():
    identity = evidence()
    scope = bytearray(136)
    struct.pack_into("<HHBBHQ", scope, 0x48, 0, 32, 1, 0, 0, 0xfed91000)
    scope[0x58:0x68] = bytes.fromhex("0308000002f01f00 0408000000f00f00")
    sources = identity["routes"]["first"]
    first = dict(begin=1, end=2, irqs={n: [1]*8 for n in sources["irqs"]},
                 disks={n: dict(reads=42, writes=6, inflight=1) for n in window.ROLES})
    last = deepcopy(first)
    last.update(begin=3, end=4)
    last["irqs"]["16"][0] += 5
    last["irqs"]["18"][1] += 3
    for number in sources["devices"][window.USB]["vectors"]:
        last["irqs"][number][2] += 1
    last["disks"]["root"].update(reads=46, inflight=0)
    return dict(ownership=identity, after=deepcopy(identity), recovery="a"*16,
                expected_sha256="b"*64, dmar=scope.hex(), before_read=first, after_read=last,
                read=dict(bytes=4096, sha256="b"*64, partition="8:2"))


class StorageWindow(unittest.TestCase):
    def setUp(self):
        self.data = fixture()
        pin = hashlib.sha256(bytes.fromhex(self.data["dmar"])).hexdigest()
        mock = patch.dict(window.route.ACPI, DMAR=pin)
        mock.start()
        self.addCleanup(mock.stop)

    def test_service_counts_are_not_ownership(self):
        result = window.audit(self.data)
        self.assertEqual(result["interrupt_sources"], dict(ioapic="0000:f0:1f.0", hpet="0000:f0:0f.0"))
        self.assertEqual((result["irq_count"], result["ahci"], result["shared_gsi18"],
                          result["xhci"]), (39, 5, 3, 8))
        self.assertEqual(result["disks"]["root"], dict(reads=4, writes=0, inflight_samples=[1, 0]))
        self.assertTrue(result["observed_root_reads_and_ahci"])
        for name in ("interrupt_attribution_proven", "prior_work_retired",
                     "continuous_isolation_proven", "independent_recovery_proven"):
            self.assertIs(result[name], False)
        self.data["after_read"]["irqs"] = deepcopy(self.data["before_read"]["irqs"])
        quiet = window.audit(self.data)
        self.assertFalse(quiet["observed_root_reads_and_ahci"])
        self.assertEqual(quiet["active_irqs"], {})

    def test_bad_counter_or_file(self):
        for path, value in (
                (("after_read", "irqs", "16", 7), 0), (("after_read", "irqs", "18"), [1]*7),
                (("after_read", "irqs", "16", 2), True), (("after_read", "begin"), 2),
                (("before_read", "end"), 3), (("after_read", "disks", "efi", "reads"), 41),
                (("after_read", "disks", "root", "inflight"), -1), (("read", "bytes"), False),
                (("read", "partition"), "8:33"), (("read", "sha256"), "c"*64),
                (("after", "returned_boot"), "different"), (("dmar",), "00"*136)):
            data = deepcopy(self.data)
            node = data
            for key in path[:-1]:
                node = node[key]
            node[path[-1]] = value
            with self.subTest(path=path), self.assertRaises(ValueError):
                window.audit(data)

    def test_missing_or_unknown_irq(self):
        for missing in (True, False):
            irqs = self.data["after_read"]["irqs"]
            if missing:
                prior = irqs.pop("18")
            else:
                irqs["18"] = prior
                irqs["999"] = [1]*8
            with self.assertRaises(ValueError):
                window.audit(self.data)

    def test_scope_shape(self):
        for off, val in ((0x50, 1), (0x59, 10), (0x5c, 1), (0x66, 31), (0x67, 8)):
            raw = bytearray.fromhex(self.data["dmar"])
            raw[off] = val
            with self.subTest(off=off), patch.dict(window.route.ACPI, DMAR=hashlib.sha256(raw).hexdigest()):
                with self.assertRaises(ValueError):
                    window.interrupt_sources(raw)

    def test_nonregular_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            link = Path(tmp)/"link"
            link.symlink_to(tmp)
            with self.assertRaises(ValueError):
                window.read_archive(link, {})
