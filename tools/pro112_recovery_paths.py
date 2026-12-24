"""Bind the latest Pro return to Ubuntu PCI groups and storage paths, read-only."""
import argparse
import json
import os
from pathlib import Path
import re
import stat

from pro112_binding import require
import pro112_peer_routes as routes
import pro112_return_audit as returns
from pro112_route_hold import CARD, PORT, text

MSI = "0x00000000fee00000 0x00000000feefffff msi"
LOW = "0x0000000000000000 0x0000000000ffffff direct-relaxable"
WIDE = {"0000:00:03.0", "0000:00:16.0", "0000:00:1b.0", routes.USB, routes.SATA, routes.TBT}
RP05 = "0000:00:1c.4"


def block(dev):
    """Follow the kernel block device number, not an assumed sda/sdb order."""
    number = f"{os.major(dev)}:{os.minor(dev)}"
    partition = (Path("/sys/dev/block") / number).resolve(strict=True)
    require(text(partition / "dev") == number and (partition / "partition").is_file(),
            "missing or non-partition block device")
    path = [p for p in partition.parts if re.fullmatch(r"[0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-7]", p)]
    return dict(dev=number, parent=text(partition.parent / "dev"), pci=path)


def storage(volume):
    require(re.fullmatch(r"[0-9a-fA-F]{8}", volume), "workspace volume format")
    matches = [p for p in Path("/dev/disk/by-uuid").iterdir()
               if re.fullmatch(r"(?i)[a-f0-9]{4}-[a-f0-9]{4}", p.name) and
               p.name.replace("-", "").lower() == volume.lower()]
    require(len(matches) == 1, "missing or ambiguous workspace")
    usb = matches[0].stat()
    require(stat.S_ISBLK(usb.st_mode) and os.path.ismount("/boot/efi"), "workspace or EFI unavailable")
    return dict(workspace=block(usb.st_rdev), root=block(os.stat("/").st_dev),
                efi=block(os.stat("/boot/efi").st_dev))


def snapshot(volume):
    boot = text(Path("/proc/sys/kernel/random/boot_id"))
    peers = {}
    for p in Path("/sys/class/iommu/dmar1/devices").iterdir():
        group = (p / "iommu_group").resolve(strict=True)
        peers[p.name] = dict(group=group.name, reserved=text(group / "reserved_regions").splitlines(),
                             streaming=int(text(p / "dma_mask_bits")),
                             coherent=int(text(p / "consistent_dma_mask_bits")),
                             reset=text(p / "reset_method").split() if (p / "reset_method").exists() else [])
    return dict(boot=boot, peers=peers, disks=storage(volume))


def audit(evidence):
    first, last = evidence["first"], evidence["last"]
    require(first == last, "changed ownership or recovery path")
    peer = evidence["routes"]
    report = routes.audit(peer["route"], peer["first"], peer["last"])
    require(report == peer["report"], "route summary mismatch")
    require(re.fullmatch(r"[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}", first["boot"]) and
            first["boot"] == peer["route"]["ubuntu"]["boot"] == evidence["returned_boot"],
            "different Ubuntu return")
    devices = peer["first"]["devices"]
    peers = first["peers"]
    require(peers.keys() == devices.keys(), "unaccounted requester")
    groups = set()
    for name, p in peers.items():
        mask = 64 if name in WIDE else 32
        require(p["group"] == devices[name]["group"] and
                all(type(p[k]) is int and p[k] == mask for k in ("streaming", "coherent")),
                "different group or DMA mask")
        require(p["reserved"] == ([LOW, MSI] if name in routes.LPC else [MSI]),
                "unexpected group reservation")
        groups.add(p["group"])
    require(peers[CARD]["reset"] == report["enabled_reset_methods"] == ["bus"] and
            peers[PORT]["reset"] == ["pm"] and peers[routes.USB]["reset"] == [] and
            peers[routes.SATA]["reset"] == ["pm", "bus"], "changed reset dependencies")
    disks = first["disks"]
    require(disks.keys() == {"root", "efi", "workspace"}, "missing recovery dependency")
    root, efi, workspace = (disks[name] for name in ("root", "efi", "workspace"))
    parts = {d["dev"] for d in disks.values()}
    parents = {d["parent"] for d in disks.values()}
    require(len(parts) == 3 and len(parents) == 2 and parts.isdisjoint(parents) and
            all(re.fullmatch(r"[0-9]+:[0-9]+", n) for n in parts | parents) and
            root["parent"] == efi["parent"] and root["pci"] == efi["pci"] == [RP05, routes.SATA] and
            workspace["pci"] == [routes.USB], "recovery disk or PCI ancestry changed")
    critical = [CARD, PORT, routes.USB, RP05, routes.SATA]
    masters = peer["route"]["bus_master_enabled"]
    unbound = sorted(name for name in masters if devices[name]["driver"] is None)
    require(unbound == ["0000:00:00.0", "0000:03:00.0"] and
            devices[PORT]["driver"] == devices[RP05]["driver"] == "pcieport", "changed driver coverage")
    require(all(n in masters for n in critical) and
            len({peers[n]["group"] for n in critical}) == len(critical), "critical path changed")
    return dict(functions=len(peers), groups_with_msi_reservation=len(groups),
                low_direct_relaxable_group=sorted(routes.LPC), unbound_bus_master_enabled=unbound,
                dma_mask_64=sorted(WIDE), dma_mask_32=sorted(set(peers)-WIDE),
                ubuntu_and_efi=root["pci"], evidence_workspace=workspace["pci"],
                recovery_controllers_on_same_remapper=True,
                peer_release_proven=False, firmware_exclusion_proven=False,
                outstanding_work_retired=False, independent_recovery_proven=False,
                native_takeover=False)


def binding(directory, volume, returned):
    first = snapshot(volume)
    peer = routes.collect(directory)
    evidence = dict(returned_boot=returned, first=first, routes=peer, last=snapshot(volume))
    return dict(evidence=evidence, report=audit(evidence))


def collect(directory, trial, payloads):
    # Revalidate the archived transition before using its workspace and
    # returned boot as local selectors. Do not open or mount any volume.
    archive = returns.PayloadAudit(payloads)
    returns.verify(trial, archive)
    require(archive.report()["complete_marker_sets"] == 1, "incomplete return")
    volume = json.loads((trial / "run.json").read_text())["workspace_uuid"]
    returned, = archive.returns
    return binding(directory, volume, returned)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--ubuntu", type=Path, nargs=3, metavar=("ACPI", "TRIAL", "PAYLOADS"))
    source.add_argument("--replay", type=Path)
    args = parser.parse_args()
    if args.ubuntu:
        result = collect(*args.ubuntu)
    else:
        saved = json.loads(args.replay.read_text())
        result = audit(saved["evidence"])
        require(result == saved["report"], "ownership report changed")
    print(json.dumps(result, indent=2))
