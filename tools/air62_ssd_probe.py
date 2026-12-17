#!/usr/bin/env python3
"""Capture a clean Ubuntu reference or verify a standalone Air6,2 SSD receipt."""

import argparse
import hashlib
import json
from pathlib import Path
import re

from air61_ssd_probe import AIR62_SAMPLES, clean_ubuntu_reference, read_port_trace_for_profile, require

RECEIPT = "srvros-work/air62-ssd-probe.log"
FAT_RECEIPT = "srvros-work/air62-ssd-fat.log"
EFI_NAMES = ("BOOTX64.CSV", "grub.cfg", "grubx64.efi", "mmx64.efi", "shimx64.efi")
PARTITION_RECEIPT = "srvros-work/air62-ssd-partition.log"
LAYOUT = [dict(lba=4096, sectors=614400, efi=1), dict(lba=618496, sectors=236359614, efi=0)]
WINDOWS = [(0, 8, 1), (32, 16, 2), (614392, 8, 1)]


def efi_reference(directory=Path("/boot/efi/EFI/ubuntu")):
    entries = list(directory.iterdir())
    expected = {n.lower() for n in EFI_NAMES}
    require(len(entries) == len(expected) and all(
        p.name.isascii() and p.name.lower() in expected and not p.is_symlink() and p.is_file()
        and 0 < p.stat().st_size <= 4 * 1024 * 1024 for p in entries), "Unexpected Ubuntu EFI directory")
    paths = {p.name.lower(): p for p in entries}
    require(paths.keys() == expected, "Duplicate or missing EFI name")
    files = []
    for name in EFI_NAMES:
        data = paths[name.lower()].read_bytes()
        files.append(dict(name=name, size=len(data), sha256=hashlib.sha256(data).hexdigest()))
    return files


def compare_receipt(receipt, release, volume, baseline, *, partition=False, fat=False):
    require(not fat or partition, "FAT32 requires partition proof")
    require(re.fullmatch("[0-9a-f]{16}", release) and re.fullmatch("[0-9a-f]{8}", volume),
            "Invalid release or volume")
    profile = ("air62-ssd: profile srvros.storage=ram srvros.capture=air62-ssd-read-only "
               f"srvros.workspace-volume={volume} srvros.ssd-release={release}")
    if partition:
        profile += " srvros.ssd-partition-read=1"
    if fat:
        profile += " srvros.ssd-efi-fat32=1"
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
    if fat:
        files = baseline.get("efi_files", [])
        require(tuple(f["name"] for f in files) == EFI_NAMES and all(
            type(f["size"]) is int and 0 < f["size"] <= 4 * 1024 * 1024 and
            re.fullmatch("[0-9a-f]{64}", f["sha256"]) for f in files), "Invalid EFI file reference")
        expected.extend(["air62-ssd-mount: type=fat32 read_only=yes",
                         f"air62-ssd-dir: path=/EFI/ubuntu files={len(files)}"])
        expected.extend("air62-ssd-file: name={name} bytes={size} sha256={sha256}".format(**f) for f in files)
        expected.append("air62-ssd-unmount: released=yes")
    expected.append("air62-ssd: result=PASS internal_mounted=no ata_writes=0")
    require([line for line in rows if not line.startswith(
        ("air62-ssd-controller:", "air62-ssd-reset:", "air62-ssd-port:"))] == expected and
        rows[-1] == expected[-1], "Air6,2 receipt identity, completion or hashes differ")
    result = dict(status="PASS", release=release, volume=volume, samples=baseline["samples"], trace=trace)
    if partition:
        result.update(partition_layout=LAYOUT, partition_samples=samples, partition_read_commands=4)
    if fat:
        result.update(efi_files=files, fat32_unmounted=True)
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
        command.add_argument("--fat32", action="store_true", help="require the v3 EFI directory and file proof")
    args = parser.parse_args()
    if args.fat32 and not args.partition:
        parser.error("--fat32 requires --partition")
    if args.action == "reference":
        result, _, _ = clean_ubuntu_reference(args.disk, air62=True, partition=args.partition)
        if args.fat32:
            result["efi_files"] = efi_reference()
    else:
        result = compare_receipt(args.receipt.read_text(), args.release, args.volume,
                                 json.loads(args.baseline.read_text()), partition=args.partition, fat=args.fat32)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
