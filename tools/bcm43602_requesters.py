"""Compare a fenced MacBookPro12,1 PCI inventory with the captured topology.

The Linux group column is a hint about shared ownership, never a domain ID
for SrvrOS. No result authorizes translation or device DMA.
"""
import json
from pathlib import Path
import re

BASELINE = Path(__file__).with_name("fixtures") / "bcm43602-pro121-pci.tsv"


def bdf(rid):
    return f"{rid >> 8:02x}:{(rid >> 3) & 31:02x}.{rid & 7}"


def linux_snapshot():
    devices = Path("/sys/bus/pci/devices")
    rows = {}
    for path in sorted(devices.glob("0000:*")):
        name = path.name[5:]
        with (path / "config").open("rb") as stream:
            header = stream.read(64)
        if len(header) != 64 or header[:2] == b"\xff\xff":
            raise ValueError(f"Cannot read {name}")
        group = (path / "iommu_group").resolve() if (path / "iommu_group").exists() else None
        unit = (path / "iommu").resolve() if (path / "iommu").exists() else None
        driver = (path / "driver").resolve().name if (path / "driver").exists() else None
        rows[name] = dict(id=int.from_bytes(header[:4], "little"),
                          class_rev=int.from_bytes(header[8:12], "little"), header=header[14],
                          buses=int.from_bytes(header[24:27], "little") if header[14] & 127 == 1 else 0,
                          command=int.from_bytes(header[4:6], "little"), driver=driver,
                          group=group.name if group else None,
                          members=sorted(p.name[5:] for p in (group / "devices").iterdir()) if group else [],
                          reserved=(group / "reserved_regions").read_text().splitlines() if group else [],
                          unit=(unit / "intel-iommu/address").read_text().strip() if unit else None)
    return rows


def baseline():
    rows = {}
    for line in BASELINE.read_text().splitlines()[1:]:
        name, ident, cr, header, buses, group = line.split()
        rows[name] = dict(id=int(ident, 16), class_rev=int(cr, 16), header=int(header, 16),
                          buses=int(buses, 16), linux_group=group)
    return rows


def compare_linux(rows):
    expected = baseline()
    if rows.keys() != expected.keys():
        raise ValueError("PCI population changed")
    for name, row in rows.items():
        ref = expected[name]
        members = sorted(k for k, v in expected.items() if v["linux_group"] == ref["linux_group"])
        if name == "00:02.0":
            members = []
        if (any(row[k] != ref[k] for k in ("id", "class_rev", "header", "buses")) or
                row["members"] != members or row["unit"] != ("fed91000" if members else None)):
            raise ValueError(f"Linux route or group changed for {name}")


def decode(lines, other_masters):
    expected = baseline()
    if len(lines) != len(expected) + 1:
        raise ValueError("Incomplete PCI inventory")
    rows = {}
    for line in lines[:-1]:
        match = re.fullmatch(r"bcm43602-peer: rid=(\d+) id=(\d+) class_rev=(\d+) header=(\d+) "
                             r"buses=(\d+) early=(\d+) late=(\d+)", line)
        if not match:
            raise ValueError("Malformed PCI requester")
        rid, ident, cr, header, buses, early, late = map(int, match.groups())
        name = bdf(rid)
        ref = expected.get(name)
        if (not ref or name in rows or max(early, late) >= 65535 or
                (ident, cr, header, buses) != (ref["id"], ref["class_rev"], ref["header"], ref["buses"])):
            raise ValueError(f"Unexpected or unstable requester {name}")
        if name == "03:00.0" and (early != 2 or late != 2):
            raise ValueError("Wi-Fi fence changed")
        rows[name] = dict(**ref, early=early, late=late, bridge=bool(header & 1))
    peers = sorted(rows.keys() - {"00:02.0", "03:00.0"})
    early, late = ([k for k in peers if rows[k][stage] & 4] for stage in ("early", "late"))
    if (len(early) != other_masters or lines[-1] !=
            f"bcm43602-peers: count={len(rows)} early={len(early)} late={len(late)} stable=1 fenced=1 live_allowed=0"):
        raise ValueError("Unverified PCI snapshot counts, topology or fence")
    return dict(functions=rows, early_enabled=early, late_enabled=late,
                enabled=sorted(set(late)-set(early)), disabled=sorted(set(early)-set(late)))


if __name__ == "__main__":
    snapshot = linux_snapshot()
    compare_linux(snapshot)
    print(json.dumps(snapshot, indent=2))
