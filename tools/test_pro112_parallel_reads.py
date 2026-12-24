"""Offline USB/SATA evidence and ownership mutations."""
from copy import deepcopy
import hashlib
import unittest
from unittest.mock import Mock, patch

import pro112_parallel_reads as reads
from test_pro112_storage_window import fixture


def example():
    base = fixture()
    base["after_read"].update(begin=100, end=101)
    base["after_read"]["disks"]["workspace"]["reads"] += 4
    logs, expected = {}, {}
    for index, name in enumerate(reads.LOGS):
        expected[name] = dict(bytes=512, sha256=str(index)*64)
        logs[name] = dict(read=dict(partition="8:33", **expected[name]),
                          spans=[[10+index*10, 16+index*10, 512]])
    usb = dict(depth=1, state="running", cache="write through", fua="0")
    owners = dict(tree=deepcopy(reads.owners.TREE), queues={
        "sata": dict(dev="8:0", depth=32, state="running", cache="write back", fua="0", empty=False),
        "3-2": dict(dev="8:32", empty=False, **usb), "3-4": dict(dev="8:16", empty=True, **usb)})
    return dict(window=base, mount=dict(read_only=True, partition="8:33"), logs=logs, expected=expected,
                root_spans=[[13, 44, 4096]], samples=[[15, 1, 1, 2, 18], [31, 1, 1, 0, 35]],
                before=owners, after=deepcopy(owners))


class ParallelReads(unittest.TestCase):
    def setUp(self):
        self.data = example()
        pin = hashlib.sha256(bytes.fromhex(self.data["window"]["dmar"])).hexdigest()
        mock = patch.dict(reads.window.route.ACPI, DMAR=pin)
        mock.start()
        self.addCleanup(mock.stop)

    def test_overlap(self):
        report = reads.audit(self.data)
        self.assertEqual((report["read_overlap_ns"], report["usb_bytes"]), (19, 2048))
        self.assertEqual(report["root_usb_root_busy"], 1)
        self.assertTrue(report["observed_both"])
        self.assertFalse(report["simultaneous_dma_proven"])
        self.assertFalse(report["native_takeover"])
        self.assertEqual(report["dependencies"]["usb_interfaces"], 11)
        self.assertFalse(report["dependencies"]["independent_input_proven"])
        self.assertFalse(report["dependencies"]["storage_drain_proven"])

    def test_separate_or_quiet(self):
        self.data["root_spans"] = [[46, 55, 4096]]
        report = reads.audit(self.data)
        self.assertEqual(report["read_overlap_ns"], 0)
        self.assertFalse(report["observed_both"])
        self.data["root_spans"] = [[11, 15, 4096]]
        self.data["window"]["after_read"]["disks"]["workspace"]["reads"] -= 4
        self.assertFalse(reads.audit(self.data)["observed_both"])

    def test_bad_evidence(self):
        for path, value in (
                (("mount", "read_only"), 1), (("mount", "partition"), "8:1"),
                (("logs", "exit.log", "read", "partition"), "8:2"),
                (("expected", "ecam.log", "sha256"), "c"*64),
                (("logs", "window.log", "spans", 0, 2), 511),
                (("logs", "exit.log", "spans", 0, 0), 23),
                (("window", "after_read", "disks", "workspace", "writes"), 7),
                (("root_spans",), [[1, 11, 4096]]), (("samples",), []),
                (("samples", 0, 1), True), (("samples", 0, 3), -1), (("samples", 1, 0), 16)):
            data = deepcopy(self.data)
            node = data
            for key in path[:-1]:
                node = node[key]
            node[path[-1]] = value
            with self.subTest(path=path), self.assertRaises(ValueError):
                reads.audit(data)
        del self.data["logs"]["boot.log"]
        with self.assertRaises(ValueError):
            reads.audit(self.data)

    def test_multichunk(self):
        length = (1 << 20)+25
        spans = [[7, 11, 1 << 20], [15, 22, 25]]
        self.assertEqual(reads.intervals(spans, length, 1, 23), 22)
        for bad in (spans[::-1], spans[:1], spans+[[25, 30, 1]], [[1, 20, length]]):
            with self.assertRaises(ValueError):
                reads.intervals(bad, length, 0, 40)

    def test_mount_must_be_read_only_and_match_partition(self):
        disk = self.data["window"]["ownership"]["first"]["disks"]["workspace"]
        mount = Mock()
        with patch.object(reads.os, "statvfs") as stat, patch.object(reads.window.paths, "block") as block:
            stat.return_value.f_flag = 0
            with self.assertRaises(ValueError):
                reads.check_mount(mount, disk)
            block.assert_not_called()
            stat.return_value.f_flag = reads.os.ST_RDONLY
            block.return_value = dict(disk, dev="8:1")
            with self.assertRaises(ValueError):
                reads.check_mount(mount, disk)
            block.return_value = disk
            reads.check_mount(mount, disk)
            block.assert_called_with(mount.stat().st_dev)

    def test_controller_dependencies(self):
        for key, field, value in (("3-2", "dev", "8:0"), ("3-4", "dev", "8:33"),
                                  ("3-4", "empty", False), ("3-4", "empty", 1), ("3-2", "depth", True),
                                  ("sata", "state", "offline"), ("sata", "fua", "1"),
                                  ("sata", "cache", "write through"), ("sata", "depth", 1)):
            data = deepcopy(self.data)
            data["after"]["queues"][key][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                reads.audit(data)
            data["before"] = deepcopy(data["after"])
            with self.subTest(stable=field), self.assertRaises(ValueError):
                reads.audit(data)
        for key in reads.owners.TREE:
            data = deepcopy(self.data)
            for side in ("before", "after"):
                del data[side]["tree"][key]
            with self.subTest(key=key), self.assertRaises(ValueError):
                reads.audit(data)
