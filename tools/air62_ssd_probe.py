#!/usr/bin/env python3
"""Capture a clean Ubuntu reference or verify a standalone Air6,2 SSD receipt."""

import argparse
import json
from pathlib import Path
import re

from air61_ssd_probe import AIR62_SAMPLES, clean_ubuntu_reference, read_port_trace_for_profile, require

RECEIPT = "srvros-work/air62-ssd-probe.log"
PARTITION_RECEIPT = "srvros-work/air62-ssd-partition.log"
LAYOUT = [dict(lba=4096, sectors=614400, efi=1), dict(lba=618496, sectors=236359614, efi=0)]
WINDOWS = [(0, 8, 1), (32, 16, 2), (614392, 8, 1)]


def compare_receipt(receipt, release, volume, baseline, *, partition=False):
    require(re.fullmatch("[0-9a-f]{16}", release) and re.fullmatch("[0-9a-f]{8}", volume),
            "Invalid release or volume")
    profile = ("air62-ssd: profile srvros.storage=ram srvros.capture=air62-ssd-read-only "
               f"srvros.workspace-volume={volume} srvros.ssd-release={release}")
    if partition:
        profile += " srvros.ssd-partition-read=1"
    require(baseline["gpt"] == "PASS" and baseline["partitions"] == 2 and
            tuple((s["lba"], s["sectors"]) for s in baseline["samples"]) == AIR62_SAMPLES and
            all(re.fullmatch("[0-9a-f]{64}", s["sha256"]) for s in baseline["samples"]),
            "Missing Air6,2 Ubuntu reference")
    rows = [line for line in receipt.splitlines() if line.startswith("air62-ssd")]
    reset = any(line.startswith("air62-ssd-reset:") for line in rows)
    trace = read_port_trace_for_profile(receipt, profile, reset=reset, prefix="air62-ssd")
    retired = trace["snapshots"][-1]
    require((not reset or trace["reset"]["status"] == "ready") and retired["port"] == 0 and
            not retired["cmd"] & 0xc011 and not (retired["ci"] | retired["sact"]),
            "Unproved port retirement")
    expected = [profile, "air62-ssd-device: pci=1b4b:9183 revision=14 bdf=04:00.0 sectors=236978176 block_size=512"]
    expected.extend("air62-ssd-sample: lba={lba} sectors={sectors} sha256={sha256}".format(**s)
                    for s in baseline["samples"])
    if partition:
        samples = baseline.get("partition_samples", [])
        require(baseline.get("partition_layout") == LAYOUT and
                [(s["offset"], s["sectors"], s["commands"]) for s in samples] == WINDOWS and
                all(re.fullmatch("[0-9a-f]{64}", s["sha256"]) for s in samples),
                "Missing or invalid Air6,2 partition reference")
        expected.extend("air62-ssd-gpt: lba={lba} sectors={sectors} efi={efi} read_only=yes".format(**p)
                        for p in LAYOUT)
        expected.extend("air62-ssd-partition: offset={offset} sectors={sectors} commands={commands} sha256={sha256}".format(**s)
                        for s in samples)
    expected.append("air62-ssd: result=PASS internal_mounted=no ata_writes=0")
    require([line for line in rows if not line.startswith(
        ("air62-ssd-controller:", "air62-ssd-reset:", "air62-ssd-port:"))] == expected and
        rows[-1] == expected[-1], "Air6,2 receipt identity, completion or hashes differ")
    result = dict(status="PASS", release=release, volume=volume, samples=baseline["samples"], trace=trace)
    if partition:
        result.update(partition_layout=LAYOUT, partition_samples=samples, partition_read_commands=4)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    reference = commands.add_parser("reference", help="temporarily unmount and restore Ubuntu EFI")
    reference.add_argument("disk", type=Path)
    check = commands.add_parser("check")
    check.add_argument("baseline", type=Path)
    check.add_argument("receipt", type=Path)
    check.add_argument("release")
    check.add_argument("volume")
    for command in (reference, check):
        command.add_argument("--partition", action="store_true", help="require the v2 GPT and EFI partition proof")
    args = parser.parse_args()
    if args.action == "reference":
        result, _, _ = clean_ubuntu_reference(args.disk, air62=True, partition=args.partition)
    else:
        result = compare_receipt(args.receipt.read_text(), args.release, args.volume,
                                 json.loads(args.baseline.read_text()), partition=args.partition)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
