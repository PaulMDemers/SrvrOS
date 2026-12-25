"""Observe Ubuntu IRQ and disk counters around one read of the recovery archive.

The archive is a regular file on the Ubuntu filesystem. Never open a raw
device, mount the workspace, request a reset or change an IRQ assignment.
"""
import argparse
import hashlib
import json
import mmap
import os
from pathlib import Path
import re
import stat
import struct
import time

from pro112_binding import require
import pro112_recovery_paths as paths
import pro112_route_hold as route
from pro112_peer_routes import USB
from pro112_return_audit import PayloadAudit, verify

ROLES = {"root", "efi", "workspace"}


def interrupt_sources(raw):
    """Only the two single-hop scopes of this unit's pinned include-all DRHD."""
    require(len(raw) == 136 and hashlib.sha256(raw).hexdigest() == route.ACPI["DMAR"],
            "unverified DMAR")
    require(struct.unpack_from("<HHBBHQ", raw, 0x48) == (0, 32, 1, 0, 0, 0xfed91000),
            "different include-all unit")
    result = {}
    for off, label, kind, number in ((0x58, "ioapic", 3, 2), (0x60, "hpet", 4, 0)):
        typ, length, reserved, enum_id, bus, dev, fn = struct.unpack_from("<BBHBBBB", raw, off)
        require((typ, length, reserved, enum_id) == (kind, 8, 0, number) and dev < 32 and fn < 8,
                "unexpected interrupt scope")
        result[label] = f"0000:{bus:02x}:{dev:02x}.{fn}"
    require(len(set(result.values())) == 2, "aliased interrupt sources")
    return result


def counters(evidence):
    begin = time.monotonic_ns()
    first = evidence["first"]
    require(route.text(Path("/sys/devices/system/cpu/online")) == "0-7", "CPU layout changed")
    counts = {}
    for number in evidence["routes"]["first"]["irqs"]:
        source = Path("/sys/kernel/irq") / number / "per_cpu_count"
        counts[number] = [int(n) for n in route.text(source).split(",")]
    disks = {}
    for role, device in first["disks"].items():
        node = (Path("/sys/dev/block") / device["dev"]).resolve(strict=True)
        require(route.text(node / "dev") == device["dev"], "changed block device")
        fields = [int(n) for n in route.text(node / "stat").split()]
        reads, writes = fields[0], fields[4]
        disks[role] = dict(reads=reads, writes=writes, inflight=fields[8])
    return dict(begin=begin, end=time.monotonic_ns(), irqs=counts, disks=disks)


def read_archive(path, root, spans=None):
    # Aligned direct reads avoid mistaking a page-cache hit for disk I/O.
    # A short last read is expected for files ending partway into a page.
    require(stat.S_ISREG(path.lstat().st_mode), "regular archive required")
    digest = hashlib.sha256()
    with open(path, "rb", buffering=0, opener=lambda p, f: os.open(
            p, f | os.O_DIRECT | os.O_NOFOLLOW | os.O_NONBLOCK)) as src:
        before = os.fstat(src.fileno())
        require(stat.S_ISREG(before.st_mode) and 0 < before.st_size <= 1 << 30 and
                paths.block(before.st_dev) == root, "archive outside Ubuntu root partition")
        total = 0
        with mmap.mmap(-1, 1 << 20) as buf:
            while total < before.st_size:
                if spans is not None:
                    begin = time.monotonic_ns()
                size = src.readinto(buf)
                if spans is not None:
                    spans.append([begin, time.monotonic_ns(), size])
                require(size == min(len(buf), before.st_size-total), "short archive read")
                digest.update(buf[:size])
                total += size
        after = os.fstat(src.fileno())
        require(before.st_size == after.st_size and before.st_ctime_ns == after.st_ctime_ns,
                "archive changed during read")
    return dict(bytes=total, sha256=digest.hexdigest(), partition=root["dev"])


def audit(data):
    ownership = data["ownership"]
    paths.audit(ownership)
    require(ownership == data["after"], "changed route or recovery paths")
    evidence = ownership["routes"]["first"]
    sources = interrupt_sources(bytes.fromhex(data["dmar"]))
    require(set(sources.values()).isdisjoint(evidence["devices"]), "PCI and interrupt source overlap")
    root = ownership["first"]["disks"]["root"]["dev"]
    read = data["read"]
    require(re.fullmatch("[a-f0-9]{16}", data["recovery"]) and
            re.fullmatch("[a-f0-9]{64}", data["expected_sha256"]) and
            read["partition"] == root and read["sha256"] == data["expected_sha256"] and
            type(read["bytes"]) is int and 0 < read["bytes"] <= 1 << 30, "recovery file mismatch")
    first, last = data["before_read"], data["after_read"]
    times = [s[k] for s in (first, last) for k in ("begin", "end")]
    require(all(type(t) is int and t > 0 for t in times) and
            all(a < b for a, b in zip(times, times[1:])), "overlapping or invalid sample times")
    require(first["irqs"].keys() == last["irqs"].keys() == evidence["irqs"].keys() and
            first["disks"].keys() == last["disks"].keys() == ROLES, "missing counter")
    delta = {}
    for number in evidence["irqs"]:
        a, b = first["irqs"][number], last["irqs"][number]
        require(len(a) == len(b) == 8 and all(type(x) is int and type(y) is int and
                0 <= x <= y < 1 << 32 for x, y in zip(a, b)), "IRQ counter reset or width")
        delta[number] = sum(b)-sum(a)
    disks = {}
    for role in sorted(ROLES):
        a, b = first["disks"][role], last["disks"][role]
        require(a.keys() == b.keys() == {"reads", "writes", "inflight"} and
                all(type(n) is int and 0 <= n < 1 << 64 for n in [*a.values(), *b.values()]),
                "invalid block counters")
        changes = {k: b[k]-a[k] for k in ("reads", "writes")}
        require(min(changes.values()) >= 0, "disk counter reset")
        disks[role] = dict(**changes, inflight_samples=[a["inflight"], b["inflight"]])
    usb = evidence["devices"][USB]["vectors"]
    return dict(recovery=data["recovery"], bytes=read["bytes"], disks=disks, interrupt_sources=sources,
                sample_window_ns=last["end"]-first["begin"], irq_count=len(delta),
                ahci=delta["16"], shared_gsi18=delta["18"], xhci=sum(delta[n] for n in usb),
                active_irqs={n: v for n, v in delta.items() if v},
                observed_root_reads_and_ahci=bool(disks["root"]["reads"] and delta["16"]),
                interrupt_attribution_proven=False, prior_work_retired=False,
                continuous_isolation_proven=False, independent_recovery_proven=False)


def collect(directory, trial, payloads, *, reader=None):
    archive = PayloadAudit(payloads)
    verify(trial, archive)
    require(archive.report()["complete_marker_sets"] == 1, "incomplete return")
    release = archive.recovery
    expected = archive.verified[release][0]["sha256"]["initramfs.tar"]
    volume = json.loads((trial / "run.json").read_text())["workspace_uuid"]
    returned, = archive.returns

    dmar = (directory/"DMAR.dat").read_bytes()
    interrupt_sources(dmar)
    ownership = paths.binding(directory, volume, returned)["evidence"]
    first = counters(ownership)
    path, disks = payloads/release/"initramfs.tar", ownership["first"]["disks"]
    read = read_archive(path, disks["root"]) if reader is None else reader(path, disks)
    last = counters(ownership)
    data = dict(recovery=release, ownership=ownership, after=paths.binding(directory, volume, returned)["evidence"],
                dmar=dmar.hex(), expected_sha256=expected,
                before_read=first, read=read, after_read=last)
    return dict(evidence=data, report=audit(data))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--ubuntu", type=Path, nargs=3, metavar=("ACPI", "TRIAL", "PAYLOADS"))
    group.add_argument("--replay", type=Path)
    args = parser.parse_args()
    if args.ubuntu:
        output = collect(*args.ubuntu)
    else:
        saved = json.loads(args.replay.read_text())
        output = audit(saved["evidence"])
        require(output == saved["report"], "changed window report")
    print(json.dumps(output, indent=2))
