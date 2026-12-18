#!/usr/bin/env python3
"""Capture a clean Ubuntu reference or verify a standalone Air6,2 SSD receipt."""

import argparse
import hashlib
import json
from pathlib import Path
import os
import re
import stat
import subprocess
import uuid

from air61_ssd_probe import AIR62_SAMPLES, clean_ubuntu_reference, read_port_trace_for_profile, require

RECEIPT = "srvros-work/air62-ssd-probe.log"
WALK_RECEIPT = "srvros-work/air62-ssd-walk.log"
WALK_PATHS = ("/", "/usr", "/usr/local", "/usr/local/bin")
WALK_INODES = (2, 3932161, 3932168, 4065022)
WALK_BLOCKS = (9264, 15736864, 15736871, 16261546)
EXT4_RECEIPT = "srvros-work/air62-ssd-ext4.log"
# Captured Air6,2 layout, with the two Linux runtime flags cleared.
EXT4 = dict(blocks=29544951, block_size=4096, inodes=7389184, inode_size=256,
            blocks_per_group=32768, inodes_per_group=8192, descriptor=64, journal=8,
            orphan_file=12, compat=0x103c, incompat=0x22c2, ro_compat=0x46b)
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


def ext4_metadata(s):
    """Check the live superblock independently. Never edit or replay it."""
    require(len(s) == 1024, "Short Ubuntu superblock")
    def field(offset, size=4):
        return int.from_bytes(s[offset:offset+size], "little")
    crc = 0xffffffff
    for byte in s[:1020]:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0x82f63b78 if crc & 1 else 0)
    require(field(56, 2) == 0xef53 and field(58, 2) == 1 and field(76) == 1 and
            field(72) == field(90, 2) == field(20) == field(228) == field(232) == 0 and
            not any(s[208:224] + s[336:348]) and field(84) == 11 and field(24) == field(28) == 2
            and field(36) == field(32) and s[373] == 1 and crc == field(1020),
            "Ubuntu ext4 state, geometry or CRC32C differs")
    # Mounted Ubuntu sets RECOVER and ORPHAN_PRESENT. Neither is accepted in
    # the native receipt. Only the Linux reference masks these transient bits.
    fields = dict(blocks=field(4), block_size=1024 << field(24), inodes=field(0), inode_size=field(88, 2),
                  blocks_per_group=field(32), inodes_per_group=field(40), descriptor=field(254, 2),
                  journal=field(224), orphan_file=field(640), compat=field(92),
                  incompat=field(96) & ~4, ro_compat=field(100) & ~0x10000)
    require(fields == EXT4 and any(s[104:120]), "Unexpected Ubuntu ext4 features or geometry")
    return dict(identity=hashlib.sha256(s[104:120] + s[624:628]).hexdigest(), **fields)


def ext4_reference(disk):
    root = Path(subprocess.check_output(["findmnt", "-nro", "SOURCE", "-t", "ext4", "-M", "/"],
                                       text=True).strip()).resolve(strict=True)
    sysfs = (Path("/sys/class/block") / root.name).resolve(strict=True)
    require(sysfs.parent == (Path("/sys/block") / disk.resolve(strict=True).name).resolve(strict=True)
            and int((sysfs / "partition").read_text()) == 2
            and int((sysfs / "start").read_text()) == LAYOUT[1]["lba"]
            and int((sysfs / "size").read_text()) == LAYOUT[1]["sectors"], "Wrong Ubuntu partition")
    fd = os.open(root, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW)
    try:
        info = os.fstat(fd)
        require(stat.S_ISBLK(info.st_mode) and info.st_rdev == os.stat("/").st_dev, "Root device changed")
        s = os.pread(fd, 1024, 1024)
    finally:
        os.close(fd)
    result = ext4_metadata(s)
    require((Path("/dev/disk/by-uuid") / str(uuid.UUID(bytes=s[104:120]))).resolve(strict=True) == root,
            "Root UUID differs")
    return result


def check_walk_layout(groups, extents):
    rows = [line.split(":") for line in groups.splitlines() if line[:1].isdigit()]
    require(len(rows) == 902, "Unexpected group count")
    for i, row in enumerate(rows):
        first = (i // 16) * 524288 or 1040
        count = 16 if i < 896 else 6
        require(len(row) == 7 and int(row[0]) == i and int(row[1]) == 32768*i and
                list(map(int, row[4:])) == [first+i%16, first+count+i%16, first+2*count+512*(i%16)],
                "Group metadata moved outside the captured ranges")
    sections = extents.split("File size of ")[1:]
    require(len(sections) == len(WALK_PATHS), "Missing directory extents")
    for path, block, section in zip(WALK_PATHS, WALK_BLOCKS, sections):
        require(section.startswith(path + " is 4096 ") and
                re.findall(r"(?m)^\s*0:\s*0\.\.\s*0:\s*(\d+)\.\.\s*(\d+):\s*1:\s*last,eof$", section)
                == [(str(block), str(block))], "Directory layout changed")


def directory_reference(path, block):
    st = os.lstat(path)
    require(stat.S_ISDIR(st.st_mode) and st.st_dev == os.stat("/").st_dev, "Unexpected directory")
    kinds = {stat.S_IFREG: 1, stat.S_IFDIR: 2, stat.S_IFCHR: 3, stat.S_IFBLK: 4,
             stat.S_IFIFO: 5, stat.S_IFSOCK: 6, stat.S_IFLNK: 7}
    digest = hashlib.sha256()
    # DirEntry.inode() uses the parent directory record, including mountpoints.
    with os.scandir(os.fsencode(path)) as entries:
        listing = sorted(entries, key=lambda entry: entry.name)
        for entry in listing:
            kind = kinds[stat.S_IFMT(entry.stat(follow_symlinks=False).st_mode)]
            digest.update(entry.inode().to_bytes(4, "little") + bytes((kind, len(entry.name))) + entry.name)
    return dict(inode=st.st_ino, mode=st.st_mode, links=st.st_nlink, size=st.st_size,
                block=block, entries=len(listing), sha256=digest.hexdigest())


def walk_reference():
    def output(*args):
        return subprocess.check_output(args, env=dict(os.environ, LC_ALL="C"), text=True, timeout=30)
    root = output("findmnt", "-nro", "SOURCE", "-t", "ext4", "-M", "/").strip()
    check_walk_layout(output("dumpe2fs", "-g", root), output("filefrag", "-v", *WALK_PATHS))
    dirs = [directory_reference(path, block) for path, block in zip(WALK_PATHS, WALK_BLOCKS)]
    require(tuple(d["inode"] for d in dirs) == WALK_INODES, "Directory inode changed")
    return dirs


def compare_receipt(receipt, release, volume, baseline, *, partition=False, fat=False, ext4=False, walk=False):
    require(not walk or ext4, "Directory traversal requires ext4")
    require(not ext4 or (partition and not fat), "ext4 requires the partition proof without FAT32")
    require(not fat or partition, "FAT32 requires partition proof")
    require(re.fullmatch("[0-9a-f]{16}", release) and re.fullmatch("[0-9a-f]{8}", volume),
            "Invalid release or volume")
    profile = ("air62-ssd: profile srvros.storage=ram srvros.capture=air62-ssd-read-only "
               f"srvros.workspace-volume={volume} srvros.ssd-release={release}")
    if partition:
        profile += " srvros.ssd-partition-read=1"
    if fat:
        profile += " srvros.ssd-efi-fat32=1"
    if ext4:
        profile += " srvros.ssd-ext4-super=1"
    if walk:
        profile += " srvros.ssd-ext4-walk=1"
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
    if ext4:
        meta = baseline.get("ext4", {})
        require(re.fullmatch("[0-9a-f]{64}", meta.get("identity", "")) and
                meta == dict(EXT4, identity=meta["identity"]), "Invalid Ubuntu ext4 reference")
        expected.extend([
            "air62-ssd-ext4: identity={identity} blocks={blocks} block_size={block_size} inodes={inodes} inode_size={inode_size}".format(**meta),
            "air62-ssd-groups: blocks_per_group={blocks_per_group} inodes_per_group={inodes_per_group} descriptor={descriptor} journal={journal} orphan_file={orphan_file}".format(**meta),
            "air62-ssd-features: compat={compat} incompat={incompat} ro_compat={ro_compat} state=1 last_orphan=0".format(**meta),
            "air62-ssd-ext4: superblock=compatible crc32c=valid mounted=no replay=no",
        ])
        if not walk:
            expected.append("air62-ssd-super: lba=618498 sectors=2 commands=1")
    if walk:
        dirs = baseline.get("directories", [])
        require(len(dirs) == 4 and tuple(d["inode"] for d in dirs) == WALK_INODES and
                tuple(d["block"] for d in dirs) == WALK_BLOCKS and all(
                    stat.S_ISDIR(d["mode"]) and d["size"] == 4096 and d["links"] >= 2 and
                    0 <= d["entries"] <= 1024 and re.fullmatch("[0-9a-f]{64}", d["sha256"]) for d in dirs),
                "Invalid directory reference")
        expected.append("air62-ssd-descriptors: groups=902 validated=yes")
        for depth, directory in enumerate(dirs):
            expected.append(("air62-ssd-directory: depth={depth} inode={inode} mode={mode} links={links} "
                             "size={size} block={block} entries={entries} sha256={sha256}").format(
                                 depth=depth, **directory))
        expected.append("air62-ssd-walk: released=yes mounted=no replay=no")
        counts = re.findall(r"(?m)^air62-ssd-walk-io: super=1 metadata=([0-9]{1,4})$", receipt)
        require(len(counts) == 1 and 121 <= int(counts[0]) <= 3000, "Unexpected metadata command count")
        expected.append(f"air62-ssd-walk-io: super=1 metadata={int(counts[0])}")
    expected.append("air62-ssd: result=PASS internal_mounted=no ata_writes=0")
    require([line for line in rows if not line.startswith(
        ("air62-ssd-controller:", "air62-ssd-reset:", "air62-ssd-port:"))] == expected and
        rows[-1] == expected[-1], "Air6,2 receipt identity, completion or hashes differ")
    result = dict(status="PASS", release=release, volume=volume, samples=baseline["samples"], trace=trace)
    if partition:
        result.update(partition_layout=LAYOUT, partition_samples=samples, partition_read_commands=4)
    if fat:
        result.update(efi_files=files, fat32_unmounted=True)
    if ext4:
        result.update(ext4=meta, superblock_compatible=True, mounted=False, replay=False)
    if walk:
        result.update(directories=dirs, groups=902, metadata_commands=int(counts[0]))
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
        command.add_argument("--ext4", action="store_true", help="require the v4 Ubuntu superblock proof")
        command.add_argument("--walk", action="store_true", help="require the v5 directory walk")
    args = parser.parse_args()
    if args.walk and not args.ext4:
        parser.error("--walk requires --ext4")
    if args.ext4 and (args.fat32 or not args.partition):
        parser.error("--ext4 requires --partition without --fat32")
    if args.fat32 and not args.partition:
        parser.error("--fat32 requires --partition")
    if args.action == "reference":
        result, _, _ = clean_ubuntu_reference(args.disk, air62=True, partition=args.partition)
        if args.fat32:
            result["efi_files"] = efi_reference()
        if args.ext4:
            result["ext4"] = ext4_reference(args.disk)
        if args.walk:
            result["directories"] = walk_reference()
    else:
        result = compare_receipt(args.receipt.read_text(), args.release, args.volume,
                                 json.loads(args.baseline.read_text()), partition=args.partition, fat=args.fat32,
                                 ext4=args.ext4, walk=args.walk)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
