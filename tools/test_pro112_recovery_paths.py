"""Synthetic PCI ownership and recovery path replay."""
from copy import deepcopy
import unittest

import pro112_recovery_paths as paths
import pro112_peer_routes as routes
from test_pro112_peer_routes import fixture
from pro112_route_hold import CARD, PORT, SMBUS


def evidence():
    route, inventory = fixture()
    boot = "00000000-0000-0000-0000-000000000001"
    route["ubuntu"]["boot"] = boot
    peers = {}
    for name, dev in inventory["devices"].items():
        if dev["driver"] is None and name not in ("0000:00:00.0", "0000:03:00.0"):
            dev["driver"] = "pcieport"
        bits = 64 if name in paths.WIDE else 32
        reset = {CARD: ["bus"], PORT: ["pm"], routes.SATA: ["pm", "bus"]}.get(name, [])
        regions = [paths.LOW, paths.MSI] if name in routes.LPC else [paths.MSI]
        peers[name] = dict(group=dev["group"], streaming=bits, coherent=bits, reserved=regions, reset=reset)
    report = routes.audit(route, inventory, inventory)
    peer = dict(route=route, first=inventory, last=deepcopy(inventory), report=report)
    disks = dict(root=dict(dev="8:2", parent="8:0", pci=[paths.RP05, routes.SATA]),
                 efi=dict(dev="8:1", parent="8:0", pci=[paths.RP05, routes.SATA]),
                 workspace=dict(dev="8:33", parent="8:32", pci=[routes.USB]))
    first = dict(boot=boot, peers=peers, disks=disks)
    return dict(first=first, last=deepcopy(first), routes=peer, returned_boot=boot)


class RecoveryPaths(unittest.TestCase):
    def test_paths(self):
        result = paths.audit(evidence())
        self.assertEqual(result["groups_with_msi_reservation"], 14)
        self.assertEqual(len(result["dma_mask_64"]), 6)
        self.assertIn(CARD, result["dma_mask_32"])
        self.assertEqual(result["low_direct_relaxable_group"], sorted(routes.LPC))
        self.assertEqual(result["evidence_workspace"], [routes.USB])
        self.assertIn("0000:03:00.0", result["unbound_bus_master_enabled"])
        for field in ("peer_release_proven", "firmware_exclusion_proven", "outstanding_work_retired",
                      "independent_recovery_proven", "native_takeover"):
            self.assertIs(result[field], False)

    def test_ambiguous_or_changed(self):
        for section, name, key, value in (
                ("peers", CARD, "coherent", 64), ("peers", CARD, "streaming", 32.0),
                ("peers", routes.USB, "streaming", 32), ("peers", PORT, "group", "999"),
                ("peers", SMBUS, "reserved", [paths.MSI]), ("peers", CARD, "reserved", []),
                ("peers", CARD, "reset", ["flr"]), ("peers", routes.SATA, "reset", ["pm"]),
                ("disks", "root", "pci", [routes.SATA]), ("disks", "efi", "parent", "8:32"),
                ("disks", "efi", "dev", "8:2"), ("disks", "workspace", "pci", [PORT, CARD]),
                ("disks", "workspace", "dev", "8:0")):
            data = evidence()
            data["first"][section][name][key] = value
            with self.subTest(name=name, key=key, value=value), self.assertRaises(ValueError):
                paths.audit(data)
            data["last"] = deepcopy(data["first"])
            with self.subTest(stable=name, key=key, value=value), self.assertRaises(ValueError):
                paths.audit(data)

    def test_mixed_boot_or_owners(self):
        for key in ("boot", "driver", "report", "missing"):
            data = evidence()
            if key == "boot":
                data["returned_boot"] = "another"
            elif key == "driver":
                for side in ("first", "last"):
                    data["routes"][side]["devices"]["0000:03:00.0"]["driver"] = "bound"
            elif key == "report":
                data["routes"]["report"]["native_takeover"] = True
            else:
                for side in ("first", "last"):
                    del data[side]["peers"][CARD]
            with self.subTest(key=key), self.assertRaises(ValueError):
                paths.audit(data)
