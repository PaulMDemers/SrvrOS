"""Synthetic Linux allocation inventory. No PCI or sysfs access."""
from copy import deepcopy
import unittest

import pro112_peer_routes as routes
from pro112_route_hold import CARD, MESSAGES, PORT, SMBUS, compare


def fixture():
    peers, nodes, irqs, ids = {}, {}, {}, {}
    next_irq = 100
    for name, identity in sorted(routes.IDENTITY.items()):
        members = sorted(routes.TBT_GROUP if name in routes.TBT_GROUP else
                         routes.LPC if name in routes.LPC else {name})
        driver = {routes.USB: "xhci_hcd", routes.TBT: "thunderbolt", routes.SATA: "ahci",
                  CARD: "bcma-pci-bridge"}.get(name)
        group = ids.setdefault(tuple(members), str(20+len(ids)))
        vectors = {}
        kind, count = routes.SOURCES.get(name, (None, 0))
        irq = next_irq if kind == "msi" else 0
        for index in range(count):
            irq_id = str(next_irq)
            vectors[irq_id] = kind
            action = "driver" if index == 0 else ""
            if name == routes.USB and index == 0:
                action = "xhci_hcd"
            if name == routes.TBT and index < 2:
                action = "thunderbolt"
            irqs[irq_id] = dict(chip=f"IR-PCI-{kind.upper()}-{name}", index=index,
                                trigger="edge", actions=action)
            next_irq += 1
        if name in (CARD, SMBUS):
            irq = 18
        elif name in (routes.TBT, routes.SATA, "0000:05:00.0"):
            irq = 16
        nodes[name] = dict(identity=identity, irq=irq, parent=routes.PARENTS[name[5:7]],
                           pin=3 if name == SMBUS else 1, command=3 if name == SMBUS else 6)
        peers[name] = dict(group=group, members=members, domain="DMA-FQ", driver=driver, vectors=vectors)
    for line, action in ((16, "ahci[0000:04:00.0]"), (18, "i801_smbus")):
        irqs[str(line)] = dict(chip="IR-IO-APIC", index=line, trigger="level", actions=action)
    base = dict(devices=nodes, group=[CARD], domain="DMA-FQ",
                interrupt=["IR-IO-APIC", "18", "level", "i801_smbus"])
    return compare(base, base, MESSAGES), dict(devices=peers, irqs=irqs, reset_methods=["bus"], buses=[2, 2])


class PeerRoutes(unittest.TestCase):
    def test_all_allocations_including_unhandled(self):
        route, inventory = fixture()
        result = routes.audit(route, inventory, deepcopy(inventory))
        self.assertEqual((result["functions"], result["groups"], result["allocated"]), (22, 14, 37))
        self.assertEqual(len(result["allocations_without_action"]), 21)
        self.assertEqual(len(result["linux_irq16_fields"]), 3)
        self.assertFalse(result["native_takeover"] or result["reset_witness"])

    def test_reject_misbound_or_missing_routes(self):
        route, inventory = fixture()
        usb = inventory["devices"][routes.USB]
        v0, v1, *_ = usb["vectors"]
        for path, key, bad in (
                (("irqs", v1), "chip", "IR-PCI-MSI-"+CARD), (("irqs", v1), "index", 0),
                (("irqs", v0), "actions", ""), (("irqs", v0), "trigger", "level"), (("irqs", "18"), "actions", "none"),
                (("devices", CARD), "group", usb["group"]), (("devices", PORT), "domain", "identity"),
                (("devices", routes.TBT), "members", [routes.TBT]), ((), "buses", [2, 4]),
                ((), "reset_methods", ["flr"]), (("devices", CARD), "driver", None),
                (("devices", routes.USB, "vectors"), v1, "msix"), (("irqs",), "999", {})):
            with self.subTest(path=path, key=key):
                changed = deepcopy(inventory)
                node = changed
                for item in path:
                    node = node[item]
                node[key] = bad
                with self.assertRaises(ValueError):
                    routes.audit(route, inventory, changed)
                with self.assertRaises(ValueError):
                    routes.audit(route, changed, changed)
        for item in (("devices", routes.USB, "vectors"), ("irqs",)):
            changed = deepcopy(inventory)
            node = changed
            for key in item:
                node = node[key]
            del node[v1]
            with self.assertRaises(ValueError):
                routes.audit(route, changed, changed)

    def test_reject_peer_substitution(self):
        route, inventory = fixture()
        for field in ("identity", "parent"):
            changed = deepcopy(route)
            changed["ubuntu"]["devices"][routes.TBT][field] = "other"
            with self.assertRaises(ValueError):
                routes.audit(changed, inventory, inventory)
