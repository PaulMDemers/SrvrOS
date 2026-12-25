"""Compare direct reads of the Ubuntu recovery archive and four USB return logs.

Requires the returned exFAT workspace already mounted read-only. Never
mount, open a raw disk, change an IRQ or send commands to a controller.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import time

from hardware_test import volume_mount
from pro112_binding import require
import pro112_storage_owners as owners
import pro112_storage_window as window

LOGS = ("boot.log", "ecam.log", "exit.log", "window.log")


def intervals(spans, length, start, stop):
    require(type(length) is int and 0 < length <= 1 << 30, "invalid length")
    remaining = length
    for begin, end, size in spans:
        require(all(type(x) is int for x in (begin, end, size)) and start < begin < end < stop
                and size == min(remaining, 1 << 20) and size > 0, "invalid direct read")
        remaining -= size
        start = end
    require(not remaining, "incomplete direct read")
    return start


def audit(data):
    base = data["window"]
    report = window.audit(base)
    disks = base["ownership"]["first"]["disks"]
    dependencies = owners.audit(data["before"], data["after"], disks)
    usb = disks["workspace"]
    require(data["mount"] == dict(read_only=True, partition=usb["dev"]) and
            data["mount"]["read_only"] is True, "unverified read-only mount")
    start, stop = base["before_read"]["end"], base["after_read"]["begin"]
    root = data["root_spans"]
    intervals(root, base["read"]["bytes"], start, stop)
    logs, expected = data["logs"], data["expected"]
    require(logs.keys() == expected.keys() == set(LOGS), "return set changed")
    cursor, total, overlap = start, 0, 0
    for name in LOGS:
        read = logs[name]["read"]
        require(read["partition"] == usb["dev"] and re.fullmatch("[0-9a-f]{64}", read["sha256"])
                and type(expected[name]["bytes"]) is int and
                dict(bytes=read["bytes"], sha256=read["sha256"]) == expected[name], "USB log mismatch")
        spans = logs[name]["spans"]
        cursor = intervals(spans, read["bytes"], cursor, stop)
        total += read["bytes"]
        for a, b, _ in spans:
            overlap += sum(max(0, min(b, y)-max(a, x)) for x, y, _ in root)
    # These reads of sysfs are sequential, never an atomic view of two queues.
    previous, busy = start, 0
    for begin, a, b, c, end in data["samples"]:
        require(all(type(x) is int for x in (begin, a, b, c, end)) and
                previous < begin < end < stop and min(a, b, c) >= 0, "invalid in-flight sample")
        previous = end
        busy += int(min(a, b, c) > 0)
    require(0 < len(data["samples"]) <= 512, "missing or excessive queue samples")
    require(not report["disks"]["workspace"]["writes"], "workspace writes observed")
    active = bool(overlap and report["observed_root_reads_and_ahci"]
                  and report["disks"]["workspace"]["reads"] and report["xhci"])
    return dict(window=report, dependencies=dependencies, usb_bytes=total,
                read_overlap_ns=overlap, samples=len(data["samples"]),
                root_usb_root_busy=busy, observed_both=active,
                simultaneous_dma_proven=False, native_takeover=False)


def check_mount(mount, disk):
    require(os.statvfs(mount).f_flag & os.ST_RDONLY and
            window.paths.block(mount.stat().st_dev) == disk, "need read-only returned workspace")


def collect(directory, trial, payloads):
    live = json.loads((trial/"live.json").read_text())
    data = dict(root_spans=[], logs={}, samples=[], before=owners.snapshot())

    def reader(path, disks):
        # window.collect has already verified the trial, logs, recovery and boot.
        require(live == json.loads((trial/"live.json").read_text()), "return record changed")
        volume = live["workspace_uuid"]
        mount = volume_mount(volume)
        usb = disks["workspace"]
        check_mount(mount, usb)
        folder = mount/"srvros-work"
        require((folder/".workspace").read_bytes() == f"SRVROS-WORKSPACE-V1 {volume}\n".encode()
                and re.fullmatch(r"session-[0-9a-f]{16}-[0-9a-f]{2}", live["session"]),
                "workspace or session mismatch")
        data.update(mount=dict(read_only=True, partition=usb["dev"]), expected=live["snapshots"])

        def read_usb():
            for name in LOGS:
                spans = []
                read = window.read_archive(folder/"Logs"/live["session"]/name, usb, spans)
                data["logs"][name] = dict(read=read, spans=spans)

        def inflight(role):
            node = Path("/sys/dev/block")/disks[role]["dev"]/"inflight"
            return int(node.read_text().split()[0])

        with ThreadPoolExecutor(max_workers=2) as pool:
            root = pool.submit(window.read_archive, path, disks["root"], data["root_spans"])
            flash = pool.submit(read_usb)
            for _ in range(512):
                if data["samples"] and (flash.done() or root.done()):
                    break
                data["samples"].append([time.monotonic_ns(), inflight("root"), inflight("workspace"),
                                        inflight("root"), time.monotonic_ns()])
                time.sleep(0.0002)
            flash.result()
            result = root.result()
        check_mount(mount, usb)
        return result

    data["window"] = window.collect(directory, trial, payloads, reader=reader)["evidence"]
    data["after"] = owners.snapshot()
    return dict(evidence=data, report=audit(data))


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
        require(result == saved["report"], "parallel read report changed")
    print(json.dumps(result, indent=2))
