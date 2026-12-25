"""Read-only Ubuntu inventory of the Pro's include-all unit. No device grants."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_route_hold import CARD, PORT, SMBUS, compare, snapshot, text, ubuntu

USB, SATA, TBT = "0000:00:14.0", "0000:04:00.0", "0000:07:00.0"
TBT_GROUP = {"0000:00:01.0", "0000:05:00.0", TBT,
           *(f"0000:06:0{i}.0" for i in (0, 3, 4, 5, 6))}
LPC = {"0000:00:1f.0", SMBUS}
# Fixed allocation profile for the recorded Ubuntu kernel and topology.
# IRQ and group numbers can move. Always bind by source and hardware index.
SINGLE = {"0000:00:03.0", "0000:00:16.0", "0000:00:1b.0",
          *(f"0000:00:1c.{i}" for i in (0, 2, 3, 4)),
          *(TBT_GROUP - {"0000:05:00.0", TBT})}
SOURCES = {**{p: ("msi", 1) for p in SINGLE}, USB: ("msi", 8), TBT: ("msix", 16)}
# Same conventional header byte order as pro112_route_hold.snapshot.
IDENTITY = {"0000:00:00.0": "8680040d", "0000:00:01.0": "8680010d",
            "0000:00:03.0": "86800c0d", USB: "8680318c", "0000:00:16.0": "86803a8c",
            "0000:00:1b.0": "8680208c", "0000:00:1c.0": "8680108c", PORT: "8680148c",
            "0000:00:1c.3": "8680168c", "0000:00:1c.4": "8680188c", "0000:00:1f.0": "86804b8c",
            SMBUS: "8680228c", CARD: "e414a043", "0000:03:00.0": "e4147015", SATA: "4d140016",
            **{n: "86806d15" for n in TBT_GROUP if n.startswith(("0000:05:", "0000:06:"))},
            TBT: "86806c15"}
PARENTS = {"00": "pci0000:00", "02": PORT, "03": "0000:00:1c.3", "04": "0000:00:1c.4",
           "05": "0000:00:01.0", "06": "0000:05:00.0", "07": "0000:06:00.0"}


def inventory():
    root = Path("/sys/class/iommu/dmar1/devices")
    devices = {}
    for p in root.iterdir():
        group = (p/"iommu_group").resolve(strict=True)
        devices[p.name] = dict(group=group.name, domain=text(group/"type"),
                               members=sorted(i.name for i in (group/"devices").iterdir()),
                               vectors={v.name: text(v) for v in (p/"msi_irqs").glob("*")},
                               driver=(p/"driver").resolve(strict=True).name if (p/"driver").exists() else None)
    # Walk the reverse index too. Do not import the graphics unit's IRQ.
    irqs = {}
    for p in Path("/sys/kernel/irq").iterdir():
        chip = text(p/"chip_name")
        binding = re.fullmatch(r"IR-PCI-MSIX?-(.+)", chip)
        if p.name in ("16", "18") or (binding and binding[1] in devices):
            irqs[p.name] = dict(chip=chip, index=int(text(p/"hwirq")),
                                trigger=text(p/"type"), actions=text(p/"actions"))
    return dict(devices=devices, irqs=irqs, reset_methods=text(root/CARD/"reset_method").split(),
                buses=[int(text(root/PORT/f)) for f in ("secondary_bus_number", "subordinate_bus_number")])


def audit(route, first, last):
    require(first == last, "peer inventory changed")
    base = route["ubuntu"]
    require(compare(base, base, route["boot_messages"]) == route, "inconsistent route evidence")
    nodes, peers, irqs = base["devices"], first["devices"], first["irqs"]
    require(nodes.keys() == peers.keys() == IDENTITY.keys(), "unexpected include-all membership")
    require(first["buses"] == [2, 2] and first["reset_methods"] == ["bus"] and
            [n for n in nodes if nodes[n]["parent"] == PORT] == [CARD], "RP03 scope or reset changed")
    groups, used, unhandled = {}, set(), []
    for name in sorted(peers):
        p = peers[name]
        require(nodes[name]["identity"] == IDENTITY[name] and
                nodes[name]["parent"] == PARENTS[name[5:7]], "peer identity or parent changed")
        members = sorted(TBT_GROUP if name in TBT_GROUP else LPC if name in LPC else {name})
        require(p["domain"] == "DMA-FQ" and p["members"] == members and
                groups.setdefault(p["group"], members) == members, "inconsistent IOMMU group")
        mode, count = SOURCES.get(name, (None, 0))
        require(len(p["vectors"]) == count, "allocation count changed")
        indices = set()
        for number, kind in p["vectors"].items():
            require(re.fullmatch(r"[1-9][0-9]*", number) and number in irqs and
                    number not in used and kind == mode, "unmatched PCI allocation")
            row = irqs[number]
            index = row["index"]
            require(row["chip"] == f"IR-PCI-{kind.upper()}-{name}" and
                    row["trigger"] == "edge" and type(index) is int and 0 <= index < count and
                    index not in indices, "interrupt source or index changed")
            if mode == "msi" and index == 0:
                require(nodes[name]["irq"] == int(number), "MSI base mismatch")
            if (name == USB and index == 0) or (name == TBT and index < 2):
                require(row["actions"] == p["driver"], "device handler missing or changed")
            used.add(number)
            indices.add(index)
            if not row["actions"]:
                unhandled.append([name, index])
    require(len(groups) == 14 and set(irqs) == used | {"16", "18"}, "unaccounted group or IRQ")
    for line, action in ((16, "ahci[0000:04:00.0]"), (18, "i801_smbus")):
        require(irqs[str(line)] == dict(chip="IR-IO-APIC", index=line, trigger="level", actions=action),
                "legacy handler changed")
    require(nodes[SATA]["irq"] == 16 and peers[SATA]["driver"] == "ahci" and
            peers[USB]["driver"] == "xhci_hcd" and peers[CARD]["driver"] == "bcma-pci-bridge" and
            peers[TBT]["driver"] == "thunderbolt", "driver binding changed")
    return dict(groups=len(groups), functions=len(nodes), allocated=len(used),
                allocations_without_action=sorted(unhandled), bus_masters=len(route["bus_master_enabled"]),
                gsi18=route["shared_gsi18"], linux_irq16_fields=sorted(n for n in nodes if nodes[n]["irq"] == 16),
                enabled_reset_methods=first["reset_methods"], native_takeover=False, reset_witness=False)


def collect(directory):
    before = inventory()
    route = ubuntu(directory)
    after = inventory()
    require(snapshot() == route["ubuntu"], "PCI inventory changed")
    return dict(report=audit(route, before, after), route=route, first=before, last=after)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--ubuntu", type=Path, metavar="ARCHIVED_ACPI")
    source.add_argument("--replay", type=Path)
    args = parser.parse_args()
    if args.ubuntu:
        result = collect(args.ubuntu)
    else:
        saved = json.loads(args.replay.read_text())
        result = audit(saved["route"], saved["first"], saved["last"])
        require(result == saved["report"], "summary mismatch")
    print(json.dumps(result, indent=2))
