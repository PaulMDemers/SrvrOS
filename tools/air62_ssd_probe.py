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
FILES_RECEIPT = "srvros-work/air62-ssd-files.log"  # Original v6 release
BROWSE_RECEIPT_TEMPLATE = "srvros-work/air62-ssd-browse-{release}.log"
FILES_RECEIPT_TEMPLATE = "srvros-work/air62-ssd-files-{release}.log"
FILE_PATHS = ("/", "/usr", "/usr/share", "/usr/share/common-licenses")
FILE_INODES = (2, 3932161, 3932170, 4065166)
FILE_MAPS = ((9264,), (15736864,), (15736873, 15912959, 15921823), (16261605,))
FILE_BLOCKS = tuple(row[0] for row in FILE_MAPS)
FILE_SIZES = tuple(len(row)*4096 for row in FILE_MAPS)
FILES = [
    dict(name="BSD", inode=4085879, size=1499, first=16842080, blocks=1,
         sha256="5d588eb3b157d52112afea935c88a7ff9efddc1e2d95a42c25d3b96ad9055008"),
    dict(name="Apache-2.0", inode=4085877, size=11358, first=16842075, blocks=3,
         sha256="cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"),
    dict(name="GPL-3", inode=4103166, size=35149, first=16842103, blocks=9,
         sha256="3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"),
]
RANGE_PATHS = ("/", "/var", "/var/tmp", "/var/tmp/srvros-air62-ranges")
RANGE_INODES = (2, 2359297, 2359310, 2522747)
RANGE_BLOCKS = (9264, 9445408, 16101970, 27785695)
# Each run gives the logical start, physical start and block count.
RANGE_FILES = [
    dict(name="large.bin", inode=2522748, size=4194427, first=27503616, blocks=1025,
         runs=[[0, 27503616, 1024], [1024, 27514880, 1]],
         sha256="9c6889d67af7abc4c33a6d756b8873373cc3eef6a5817bb3c536fb73616eebf7"),
    dict(name="fragmented.bin", inode=2522749, size=917577, first=29457920, blocks=225,
         runs=[[0, 29457920, 64], [64, 29458016, 161]],
         sha256="29ac5ca2d3442765c8ce58561a40080b197e42ccd480bac777004de907455ec2"),
    dict(name="sparse.bin", inode=2522750, size=8388695, first=24809504, blocks=2049,
         runs=[[32, 24809504, 2], [1024, 24810496, 4], [2016, 24811488, 1]],
         sha256="8a61d98161b17feb8b9f5d7eadbec6b47e86fbe044b0e988dfeb3d486b6bc963"),
]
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


def check_groups(groups):
    rows = [line.split(":") for line in groups.splitlines() if line[:1].isdigit()]
    require(len(rows) == 902, "Unexpected group count")
    for i, row in enumerate(rows):
        first = (i // 16) * 524288 or 1040
        count = 16 if i < 896 else 6
        require(len(row) == 7 and int(row[0]) == i and int(row[1]) == 32768*i and
                list(map(int, row[4:])) == [first+i%16, first+count+i%16, first+2*count+512*(i%16)],
                "Group metadata moved outside the captured ranges")


def check_walk_layout(groups, extents):
    check_groups(groups)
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


def check_file_layout(groups, extents, ranges=False):
    check_groups(groups)
    if ranges:
        paths = [(p, 4096, (b,)) for p, b in zip(RANGE_PATHS, RANGE_BLOCKS)]
        for f in RANGE_FILES:
            blocks = [0]*f["blocks"]
            for logical, physical, count in f["runs"]:
                blocks[logical:logical+count] = range(physical, physical+count)
            paths.append((RANGE_PATHS[-1]+"/"+f["name"], f["size"], tuple(blocks)))
    else:
        paths = list(zip(FILE_PATHS, FILE_SIZES, FILE_MAPS))
        for f in FILES:
            paths.append((FILE_PATHS[-1]+"/"+f["name"], f["size"],
                          tuple(range(f["first"], f["first"]+f["blocks"]))))
    sections = extents.split("File size of ")[1:]
    require(len(sections) == len(paths), "Missing file or directory extents")
    for (path, size, blocks), section in zip(paths, sections):
        require(section.startswith(f"{path} is {size} ") and "of 4096 bytes)" in section.splitlines()[0],
                "Unexpected path, length or block size")
        logical = 0
        rows = [line for line in section.splitlines() if re.match(r"\s*\d+:", line)]
        for index, line in enumerate(rows):
            match = re.fullmatch(r"\s*(\d+):\s*(\d+)\.\.\s*(\d+):\s*(\d+)\.\.\s*(\d+):"
                                 r"\s*(\d+):\s*(?:\d+:\s*)?(.*)", line)
            require(match, "Invalid filefrag output")
            number, start, end, first, last, count = map(int, match.groups()[:6])
            flags = ("last,eof" if end+1 == len(blocks) else "last") if index == len(rows)-1 else ""
            require(number == index and logical <= start < len(blocks) and not any(blocks[logical:start]) and
                    first > 0 and end+1 == start+count and
                    0 < count <= len(blocks)-start and last+1 == first+count and
                    blocks[start:end+1] == tuple(range(first, last+1)) and
                    match[7].strip() == flags,
                    "Ubuntu file or directory extent changed")
            logical = end+1
        require(rows and not any(blocks[logical:]), "Incomplete extent coverage")


def regular_reference(ranges=False):
    result = []
    for expected in (RANGE_FILES if ranges else FILES):
        path = Path(RANGE_PATHS[-1] if ranges else FILE_PATHS[-1]) / expected["name"]
        with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC), "rb") as f:
            st = os.fstat(f.fileno())
            require(stat.S_ISREG(st.st_mode) and st.st_dev == os.stat("/").st_dev and
                    st.st_ino == expected["inode"] and st.st_size == expected["size"], "File identity changed")
            digest = hashlib.file_digest(f, "sha256").hexdigest()
            require(digest == expected["sha256"] and os.fstat(f.fileno()).st_ctime_ns == st.st_ctime_ns,
                    "Ubuntu file changed")
            result.append(dict(expected, sha256=digest))
    return result


def file_directories(ranges=False):
    paths, blocks = (RANGE_PATHS, RANGE_BLOCKS) if ranges else (FILE_PATHS, FILE_BLOCKS)
    dirs = []
    for path, block in zip(paths, blocks):
        if ranges and path == "/var/tmp":
            # systemd-private directories change during shutdown and startup.
            st = os.lstat(path)
            require(stat.S_ISDIR(st.st_mode) and st.st_dev == os.stat("/").st_dev, "Unexpected temporary directory")
            dirs.append(dict(inode=st.st_ino, mode=st.st_mode, size=st.st_size, block=block))
        else:
            dirs.append(directory_reference(path, block))
    require(tuple(d["inode"] for d in dirs) == (RANGE_INODES if ranges else FILE_INODES), "Directory inode changed")
    return dirs


def files_reference(ranges=False):
    def output(*args):
        return subprocess.check_output(args, env=dict(os.environ, LC_ALL="C"), text=True, timeout=30)
    root = output("findmnt", "-nro", "SOURCE", "-t", "ext4", "-M", "/").strip()
    paths, files = (RANGE_PATHS, RANGE_FILES) if ranges else (FILE_PATHS, FILES)
    targets = [paths[-1]+"/"+f["name"] for f in files]
    check_file_layout(output("dumpe2fs", "-g", root), output("filefrag", "-v", *paths, *targets), ranges)
    return dict(directories=file_directories(ranges), regular_files=regular_reference(ranges))


DEMAND_PATHS = ("/etc/debian_version", "/usr/share/distro-info/devuan.csv", "/usr/share/common-licenses/Artistic")


def demand_reference():
    samples = []
    for name in DEMAND_PATHS:
        path = Path(name)
        st = path.lstat()
        require(path.resolve(strict=True) == path and stat.S_ISREG(st.st_mode) and st.st_mode & 4 and
                st.st_dev == Path("/").stat().st_dev and 0 < st.st_size <= 65536, "Invalid public sample")
        samples.append(dict(path=name, size=st.st_size, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    for folder, count in (("common-licenses", 14), ("distro-info", 4)):
        entries = [f for f in (Path("/usr/share") / folder).iterdir() if stat.S_ISREG(f.lstat().st_mode)]
        require(len(entries) == count, "Public directory contents changed")
    require([s["size"] for s in samples[1:]] == [468, 6111], "Automatic trial sizes changed")
    return samples


DESKTOP_LINKS = (("/etc/os-release", "/usr/lib/os-release", 410),
                 ("/usr/share/common-licenses/LGPL", "/usr/share/common-licenses/LGPL-3", 7652))


def desktop_reference():
    links = []
    for name, target, size in DESKTOP_LINKS:
        path = Path(name)
        require(path.is_symlink() and path.resolve(strict=True) == Path(target), "SSD link changed")
        st = path.stat()
        require(stat.S_ISREG(st.st_mode) and st.st_mode & 4 and st.st_dev == Path("/").stat().st_dev and
                st.st_size == size, "Unexpected SSD document")
        links.append(dict(path=name, size=size, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    count = sum(1 for item in Path("/usr/share/doc").iterdir()
                if item.is_symlink() or (item.lstat().st_mode & 5 == 5 and item.is_dir()))
    require(256 < count <= 8192, "Expected a multi-page documentation folder")
    return dict(links=links, doc_entries=count)


def read_completion(line):
    counters = "complete sequence command latest us lba sectors prdbc".split()
    registers = "before_is is tfd serr ci sact d2h clb fb".split()
    if " prior_is=" in line:
        registers.extend(("prior_is prior_serr before_serr before_ssts before_tfd before_sig "
                          "before_cmd before_ci before_sact ssts sig").split())
    pairs = [word.split("=", 1) for word in line.split()[1:]]
    require([p[0] for p in pairs] == counters + registers and all(len(p) == 2 for p in pairs),
            "Malformed last read evidence")
    row = dict(pairs)
    for key in counters:
        require(re.fullmatch(r"[0-9]{1,20}", row[key]) and int(row[key]) < 2**64, "Invalid read counter")
        row[key] = int(row[key])
    for key in registers:
        mask = r"0x[0-9a-f]{16}" if key in ("clb", "fb") else r"0x0{8}[0-9a-f]{8}"
        require(re.fullmatch(mask, row[key]), "Invalid read register")
        row[key] = int(row[key], 16)
    return row


def verify_completion(read, samples, retired):
    lba, sectors = read["lba"], read["sectors"]
    before = read["before_is"]
    if "prior_is" in read:
        require((before, read["before_serr"]) in ((0, 0), (1 << 22, 0x50000)) and
                read["prior_is"] in (before, before | 0x21) and
                read["prior_serr"] == read["before_serr"] == read["serr"] and
                read["before_ssts"] == read["ssts"] == 0x133 and
                read["before_sig"] == read["sig"] == 0x101 and read["before_tfd"] == 0x50 and
                read["before_cmd"] & 0x11 == 0x11 and not (read["before_ci"] | read["before_sact"]),
                "Unexpected or changed pre-command baseline")
    else:
        require(not (before | read["serr"]), "Unproved nonzero baseline")
    require(read["complete"] == 1 and 0 < read["sequence"] <= read["command"] == read["latest"] and
            0 < read["us"] <= samples[0]["us"] and 618496 <= lba < 236978104 and
            1 <= sectors <= 8 - lba % 8 and read["prdbc"] == sectors * 512 and
            not (read["ci"] | read["sact"]) and
            read["is"] == (before | 0x21) and read["tfd"] == 0x50 and read["d2h"] == 0x00504034 and
            read["clb"] and read["fb"] and read["clb"] != read["fb"],
            "Incomplete or faulted final DMA read")
    present = True
    for x in [*samples, retired]:
        require(x["clb"] == read["clb"] and x["fb"] == read["fb"] and x["fis_valid"] and
                x["d2h"] == read["d2h"], "Final read DMA or FIS changed")
        extra = x["is"] & ~(1 << 22)
        require(not extra or (present and extra == 0x21 and x is not retired),
                "Unmatched or persistent completion interrupt")
        if extra and before:
            require(x["is"] == read["is"] and x["serr"] == read["serr"], "Changed PHY baseline")
        present = bool(extra)


def read_busy(line):
    match = re.fullmatch(
        r"air62-ssd-busy: phase=(before-st|after-st) polls=([0-9]{1,6}) busy=([0-9]{1,6}) "
        r"first_us=([0-9]{1,20}) last_us=([0-9]{1,20}) cleared_us=([0-9]{1,20}) "
        r"transitions=([0-9]{1,6}) end_tfd=(0x0{8}[0-9a-f]{8}) end_ssts=(0x0{8}[0-9a-f]{8})", line)
    require(match, "Malformed SSD busy history")
    keys = "polls busy first_us last_us cleared_us transitions end_tfd end_ssts".split()
    return dict(phase=match[1], **{k: int(v, 0) for k, v in zip(keys, match.groups()[1:])})


def verify_busy(history, samples, retired, polls, elapsed):
    require([b["phase"] for b in history] == ["before-st", "after-st"] and
            sum(b["polls"] for b in history) == polls and history[0]["polls"] + 1 == samples[1]["poll"],
            "Incomplete shutdown polling history")
    for b, start, end in zip(history, samples, [samples[1], retired]):
        n, busy = b["polls"], b["busy"]
        first, last, clear = b["first_us"], b["last_us"], b["cleared_us"]
        require(0 <= busy < n and b["transitions"] < n and b["end_tfd"] == 0x50 and
                b["end_ssts"] in (0x133, 0x630) and
                (not start["decision"].endswith("ready") or n == 1) and
                (b["transitions"] or (start["tfd"], start["ssts"]) == (b["end_tfd"], b["end_ssts"])),
                "Invalid final readiness state")
        if busy:
            require(b["transitions"] and start["us"] <= first <= last <= clear <= end["us"] and
                    clear - first <= elapsed and (start["tfd"] != 0x80 or first == start["us"]),
                    "Unresolved or inconsistent busy interval")
        else:
            require(not (first or last or clear) and start["tfd"] != 0x80, "Missing busy interval")


def read_recovery(line):
    """Terminal COMRESET diagnostics never establish a clean shutdown."""
    match = re.fullmatch(
        r"air62-ssd-recovery: result=(refused|unsafe|pulse-unproved|timeout|fault|response) "
        r"hold_us=([0-9]{1,20}) wait_us=([0-9]{1,20}) polls=([0-9]{1,6})" +
        "".join(f" {key}=(0x00000000[0-9a-f]{{8}})" for key in
                ("asserted_tfd", "asserted_ssts", "tfd", "ssts", "serr", "is", "d2h")), line)
    require(match, "Malformed SATA recovery record")
    keys = "hold_us wait_us polls asserted_tfd asserted_ssts tfd ssts serr is d2h".split()
    row = dict(result=match[1], **{k: int(v, 0) for k, v in zip(keys, match.groups()[1:])})
    require(row["polls"] <= 250000 and max(row["hold_us"], row["wait_us"]) < 2**64,
            "Invalid SATA recovery bounds")
    if row["result"] == "response":
        require(1000 <= row["hold_us"] < 500000 and row["wait_us"] < 500000 and row["polls"] and
                row["asserted_tfd"] == 0x7f and not row["asserted_ssts"] & 15 and
                row["d2h"] == 0x01500034 and row["tfd"] == 0x150 and row["ssts"] == 0x133 and
                not (row["serr"] & ~0x4050002 or row["is"] & ~0x400040),
                "Unproved SATA reset response")
    return row


def shutdown_samples(receipt):
    """Decode diagnostic evidence even when the trial itself must fail."""
    fields = ("phase poll decision us port cmd tfd sig ssts sctl serr is ci sact clb fb ie sntf fbs "
              "fis_valid pio d2h sdb cap ghc global_is pi vs ccc_ctl ccc_pts em_loc em_ctl cap2 bohc").split()
    rows = []
    gates = []
    for line in receipt.splitlines():
        if line.startswith("air62-ssd-gate:"):
            gates.append(line.removeprefix("air62-ssd-gate: reason="))
        if not line.startswith("air62-ssd-snapshot:"):
            continue
        pairs = [word.split("=", 1) for word in line.split()[1:]]
        require([p[0] for p in pairs] == fields and all(len(p) == 2 for p in pairs),
                "Incomplete or duplicate readiness fields")
        row = dict(pairs)
        for key, value in row.items():
            if key in ("phase", "decision"):
                continue
            if key in ("poll", "us", "port", "fis_valid"):
                require(re.fullmatch(r"[0-9]{1,20}", value), "Invalid snapshot counter")
                row[key] = int(value)
            else:
                mask = r"0x[0-9a-f]{16}" if key in ("clb", "fb") else r"0x0{8}[0-9a-f]{8}"
                require(re.fullmatch(mask, value), "Invalid readiness register")
                row[key] = int(value, 16)
        require(row["phase"] in ("before-st", "after-st") and row["port"] == 0 and
                0 < row["poll"] <= 250000 and row["us"] < 2**64 and row["fis_valid"] in (0, 1) and
                (row["fis_valid"] or not (row["pio"] | row["d2h"] | row["sdb"])), "Invalid readiness sample")
        rows.append(row)
    require(len(gates) == 1 and re.fullmatch("[a-z-]+", gates[0]) and len(rows) <= 3,
            "Missing or invalid shutdown decision")
    result = dict(reason=gates[0], samples=rows)
    resets = [line for line in receipt.splitlines() if line.startswith("air62-ssd-recovery:")]
    if resets:
        require(len(resets) == 1 and gates == ["deadline"], "Unexpected terminal SATA recovery")
        result["recovery"] = read_recovery(resets[0])
    history = [read_busy(line) for line in receipt.splitlines() if line.startswith("air62-ssd-busy:")]
    if history:
        result["busy_history"] = history
    reads = [line for line in receipt.splitlines() if line.startswith("air62-ssd-read:")]
    if reads:
        require(len(reads) == 1, "Duplicate final read")
        result["last_read"] = read_completion(reads[0])
    return result


def read_health(rows):
    data = [line for line in rows if line.startswith(("air62-ssd-smart:", "air62-ssd-attr:", "air62-ssd-perf:"))]
    require(len(data) >= 2, "Missing SMART or read counters")
    head = re.fullmatch(r"air62-ssd-smart: snapshot=boot status=(unknown|disabled|unsupported|ok|threshold-exceeded) attributes=(\d{1,2})", data[0])
    require(head, "Invalid SMART snapshot")
    status, n = head[1], int(head[2])
    require(n == len(data)-2 and n <= 30 and (n > 0) == (status in ("ok", "threshold-exceeded")),
            "Inconsistent SMART attributes")
    attrs = {}
    for row in data[1:-1]:
        item = re.fullmatch(r"air62-ssd-attr: id=(\d{1,3}) current=(\d{1,3}) worst=(\d{1,3}) raw=(\d{1,15})", row)
        require(item, "Malformed attribute")
        key, current, worst, raw = map(int, item.groups())
        require(0 < key <= 255 and key not in attrs and max(current,worst) <= 255 and raw < 2**48,
                "Invalid or duplicate attribute")
        attrs[key] = dict(current=current, worst=worst, raw=raw)
    perf = re.fullmatch(r"air62-ssd-perf: reads=(\d{1,10}) bytes=(\d{1,20}) total_us=(\d{1,20}) max_us=(\d{1,20}) errors=0", data[-1])
    require(perf, "Missing or failed live reads")
    count, size, total, longest = map(int, perf.groups())
    require(0 < count < 2**32 and count*512 <= size <= count*4096 and not size%512 and
            0 < longest <= total <= longest*count and longest <= 5000000, "Invalid read statistics")
    smart = dict(status=status, attributes=attrs)
    for key, name, mask in ((9, "power_on_hours", 0xffffffff), (12, "power_cycles", 0xffffffff),
                            (194, "temperature_c", 0xff)):
        if key in attrs:
            smart[name] = attrs[key]["raw"] & mask
    return data, smart, dict(reads=count, bytes=size, total_us=total,
        max_us=longest, mean_us=round(total/count,2), mib_per_s=round(size*1e6/total/1048576,2))


def compare_receipt(receipt, release, volume, baseline, *, partition=False, fat=False, ext4=False, walk=False, regular=False,
                    ranges=False, browse=False, automatic=False, general=False, desktop_trial=False,
                    require_readiness=False, require_snapshot=False, require_completion=False, require_baseline=False,
                    session=False, standard=False, health=False, home=None):
    require(home is None or (home in ("trial","daily","scanout","backing","ggtt","map","flip","motion","present","wifi","saved") and health), "Home requires health evidence")
    require(not health or standard, "Health evidence requires a standard desktop")
    require(not standard or not automatic, "Standard desktop cannot use automatic evidence")
    session = session or standard
    require(not session or desktop_trial, "SSD session requires the regular desktop")
    require_baseline = require_baseline or session
    require_completion = require_completion or require_baseline
    require(not require_completion or general, "Completion proof requires general browsing")
    require_snapshot = require_snapshot or require_completion
    require(not require_snapshot or browse, "Shutdown snapshots require browsing")
    require_readiness = require_readiness or require_snapshot
    require(not require_readiness or browse, "Readiness evidence requires a browsing session")
    require(not desktop_trial or general, "Regular desktop requires general browsing")
    require(not general or browse, "General reads require browsing")
    require(not automatic or browse, "Automatic trial requires browsing")
    require(not browse or (ext4 and not walk), "Browsing requires ext4 without a terminal walk")
    require(not ranges or regular, "Range trial requires regular files")
    require(not regular or walk, "File inspection requires traversal")
    require(not walk or ext4, "Directory traversal requires ext4")
    require(not ext4 or (partition and not fat), "ext4 requires the partition proof without FAT32")
    require(not fat or partition, "FAT32 requires partition proof")
    require(re.fullmatch("[0-9a-f]{16}", release) and re.fullmatch("[0-9a-f]{8}", volume),
            "Invalid release or volume")
    boot_mode = "srvros.desktop=session srvros.ssd=read-only" if session else "srvros.capture=air62-ssd-read-only"
    profile = (f"air62-ssd: profile srvros.storage=ram {boot_mode} "
               f"srvros.workspace-volume={volume} srvros.ssd-release={release}")
    if standard:
        profile = profile.replace("srvros.ssd-release=", "srvros.desktop-release=")
        if health:
            profile += " srvros.ssd-health=read"
            if home:
                profile += f" srvros.air62-home={home}"
    elif browse:
        mode = ("explore" if automatic else "general") if general else ("auto" if automatic else "1")
        if desktop_trial:
            mode = "files" if automatic else "desktop"
        profile += " srvros.ssd-browse=" + mode
    elif partition:
        profile += " srvros.ssd-partition-read=1"
    if fat:
        profile += " srvros.ssd-efi-fat32=1"
    if ext4 and not browse:
        profile += " srvros.ssd-ext4-super=1"
    if walk:
        profile += " srvros.ssd-ext4-walk=1"
    if regular:
        profile += " srvros.ssd-ext4-files=1"
    if ranges:
        profile += " srvros.ssd-ext4-ranges=1"
    require(baseline["gpt"] == "PASS" and baseline["partitions"] == 2 and
            tuple((s["lba"], s["sectors"]) for s in baseline["samples"]) == AIR62_SAMPLES and
            all(re.fullmatch("[0-9a-f]{64}", s["sha256"]) for s in baseline["samples"]),
            "Missing Air6,2 Ubuntu reference")
    rows = [line for line in receipt.splitlines() if line.startswith("air62-ssd")]
    reset = any(line.startswith("air62-ssd-reset:") for line in rows)
    trace = read_port_trace_for_profile(receipt, profile, reset=reset, prefix="air62-ssd")
    diagnostics = [line for line in rows if line.startswith(("air62-ssd-read:", "air62-ssd-snapshot:", "air62-ssd-busy:", "air62-ssd-gate:", "air62-ssd-recovery:"))]
    evidence = shutdown_samples(receipt) if require_snapshot or diagnostics else None
    if evidence:
        require(evidence["reason"] == "ready", "SSD readiness rejected: " + evidence["reason"])
    completion = evidence.get("last_read") if evidence else None
    require(not require_completion or completion, "Missing final read evidence")
    retired = trace["snapshots"][-1]
    require((not reset or trace["reset"]["status"] == "ready") and retired["port"] == 0 and
            not retired["cmd"] & 0xc011 and not (retired["ci"] | retired["sact"]),
            "Unproved port retirement")
    if browse:
        # Match the final, stopped port only. Do not discard sticky errors.
        idle = (retired["serr"] == 0x50000 and retired["ssts"] == 0x630 and
                retired["sig"] == 0x101 and retired["tfd"] == 0x50 and
                retired["is"] in (0, 1 << 22))  # Optional PHYRDY change only
        require((not retired["serr"] or idle) and not retired["tfd"] & 0xa9 and
                not retired["is"] & (1 << 30), "Unexpected SSD shutdown fault")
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
        if not walk and not browse:
            expected.append("air62-ssd-super: lba=618498 sectors=2 commands=1")
    if browse:
        counts = re.findall(r"(?m)^air62-ssd-walk-io: super=1 metadata=([0-9]{1,4})$", receipt)
        require(len(counts) == 1 and (1 if health else 121) <= int(counts[0]) <= 3000, "Invalid metadata count")
        expected.append(f"air62-ssd-walk-io: super=1 metadata={int(counts[0])}")
        if health:
            expected.extend(["air62-ssd-mounted: path=/ssd type=ext4 lazy=yes writable=no replay=no",
                             "air62-ssd-general: public=yes writable=no links=confined replay=no"])
        else:
            require(baseline.get("licenses") == FILES and baseline.get("regular_files") == RANGE_FILES,
                    "Missing selected files")
            for directory, targets in [(FILE_PATHS[-1], FILES), (RANGE_PATHS[-1], RANGE_FILES)]:
                expected.extend((f"air62-ssd-vfs: path=/ssd{directory}/" +
                                 "{name} bytes={size} sha256={sha256}").format(**f) for f in targets)
            expected.append("air62-ssd-mounted: path=/ssd type=ext4 files=6 writable=no replay=no")
            if general:
                demand = baseline.get("demand", [])
                require(tuple(f["path"] for f in demand) == DEMAND_PATHS and
                        [f["size"] for f in demand[1:]] == [468, 6111] and
                        all(0 < f["size"] <= 65536 and re.fullmatch("[0-9a-f]{64}", f["sha256"]) for f in demand),
                        "Invalid general read references")
                expected.extend("air62-ssd-demand: path=/ssd{path} bytes={size} sha256={sha256}".format(**f) for f in demand)
                if desktop_trial:
                    links = baseline.get("links", [])
                    docs = baseline.get("doc_entries", 0)
                    require(256 < docs <= 8192 and len(links) == 2 and
                            all(f["path"] == name and f["size"] == size and re.fullmatch("[0-9a-f]{64}", f["sha256"])
                                for f, (name, _, size) in zip(links, DESKTOP_LINKS)), "Invalid desktop reference")
                    expected.extend("air62-ssd-demand: path=/ssd{path} bytes={size} sha256={sha256}".format(**f) for f in links)
                policy = "confined" if desktop_trial else "no"
                expected.append(f"air62-ssd-general: public=yes writable=no links={policy} replay=no")
        if session:
            expected.append("air62-ssd-volume: desktop=session path=/ssd mode=ro places=yes")
        # Older browse releases have only the final stopped-port snapshot.
        # Always validate a timing record if present, independently of that gate.
        readiness = None
        timing = [line for line in rows if line.startswith("air62-ssd-ready:")]
        if require_readiness or timing or evidence:
            require(len(timing) == 1, "Expected one shutdown readiness record")
            match = re.fullmatch(
                r"air62-ssd-ready: result=ready elapsed_us=([0-9]{1,6}) polls=([0-9]{1,6}) "
                r"before_tfd=(80|128) before_ssts=(307|1584) stopped_tfd=(80|128) stopped_ssts=(307|1584)",
                timing[0])
            require(match, "Invalid shutdown readiness record")
            elapsed, polls, before, link, stopped, stopped_link = map(int, match.groups())
            require(elapsed < 500_000 and 2 + (before == 128) + (stopped == 128) <= polls <= 250_000,
                    "Invalid shutdown time or sample count")
            readiness = dict(elapsed_us=elapsed, polls=polls, before_tfd=before, before_ssts=link,
                             stopped_tfd=stopped, stopped_ssts=stopped_link)
            if evidence:
                samples = evidence["samples"]
                require([x["phase"] for x in samples] == ["before-st", "after-st"] and
                        samples[0]["poll"] == 1 < samples[1]["poll"] <= polls and
                        samples[0]["us"] <= samples[1]["us"] <= retired["us"] and
                        diagnostics[-1] == "air62-ssd-gate: reason=ready", "Missing or unordered shutdown samples")
                if require_baseline or (completion and "prior_is" in completion) or "busy_history" in evidence:
                    require(not completion or "prior_is" in completion, "Missing pre-command link baseline")
                    verify_busy(evidence.get("busy_history", []), samples, retired, polls, elapsed)
                if completion:
                    require(general and diagnostics[0].startswith("air62-ssd-read:"), "Unexpected final read")
                    verify_completion(completion, samples, retired)
                for x, tfd, ssts in zip(samples, (before, stopped), (link, stopped_link)):
                    require(x["tfd"] == tfd and x["ssts"] == ssts and x["cmd"] & 0x10 and
                            (x["phase"] == "before-st" or not x["cmd"] & 0x8001) and
                            not (x["ci"] | x["sact"]) and x["sig"] == 0x101 and not x["is"] & (1 << 30),
                            "Inconsistent readiness snapshot")
                    # Use a local copy for link classification. Never alter the raw trace.
                    matched = bool(completion and x["is"] & 0x21)
                    flags = x["is"] & ~0x21 if matched else x["is"]
                    ready = tfd == 0x50 and ((ssts == 0x133 and not x["serr"]) or
                            (ssts == 0x630 and x["serr"] == 0x50000 and flags in (0, 1 << 22)))
                    decision = ("read-" if matched else "") + ("ready" if ready else "wait")
                    require(x["decision"] == decision and
                            (ready or (x["serr"] in (0, 0x50000) and flags in (0, 1 << 22))),
                            "Inconsistent readiness decision")
                require(samples[1]["poll"] >= 2 + samples[0]["decision"].endswith("wait") and
                        polls >= samples[1]["poll"] + samples[1]["decision"].endswith("wait"),
                        "Missing readiness retry")
                readiness.update(evidence)
                expected.extend(diagnostics)
            expected.append(timing[0])
        if health:
            lines, smart, perf = read_health(rows)
            expected.extend(lines)
            # IDENTIFY, 68 GPT/ESP sectors, 4 partition reads, 1 superblock.
            overhead = 74 + int(counts[0]) + (2 if smart["attributes"] else 0)
            require(completion["command"] == overhead + perf["reads"] and
                    completion["sequence"] == perf["reads"], "Unaccounted command or read count")
        if standard:
            visits = re.findall(r"(?m)^air62-ssd-standard: launches=([1-9][0-9]{0,18}) "
                                r"exits=([1-9][0-9]{0,18}) desktop_us=([1-9][0-9]{0,18})$", receipt)
            require(len(visits) == 1 and visits[0][0] == visits[0][1], "Missing or failed desktop exit")
            launches, exits, elapsed_us = map(int, visits[0])
            expected.append(f"air62-ssd-standard: launches={launches} exits={exits} desktop_us={elapsed_us}")
        sessions = re.findall(r"(?m)^air62-ssd-session: console_bytes=([1-9][0-9]{0,18}) "
                              r"desktop_bytes=([1-9][0-9]{0,18}) desktop_exit=yes commands=([1-9][0-9]{0,18})$", receipt)
        require(len(sessions) == 1 and int(sessions[0][2]) >= (1 if health else 1270), "Missing interactive reads")
        console, desktop, commands = map(int, sessions[0])
        if completion:
            require(completion["sequence"] == commands, "Stale final read sequence")
        if automatic:
            listed = 18 if general else 6
            durations = re.findall(r"(?m)^air62-ssd-auto: listed=" + str(listed) + r" desktop_us=([1-9][0-9]{0,18})$", receipt)
            require(len(durations) == 1 and int(durations[0]) >= 60_000_000 and
                    ((console == 410 and desktop == 7652) if desktop_trial else
                     (console == 468 and desktop == 6111) if general else
                     (console == FILES[0]["size"] and desktop >= FILES[0]["size"])), "Incomplete automatic desktop trial")
            expected.append(f"air62-ssd-auto: listed={listed} desktop_us={durations[0]}")
            if desktop_trial:
                expected.append(f"air62-ssd-desktop: doc_entries={docs}")
        expected.append(f"air62-ssd-session: console_bytes={console} desktop_bytes={desktop} "
                        f"desktop_exit=yes commands={commands}")
    if walk:
        dirs = baseline.get("directories", [])
        inodes = RANGE_INODES if ranges else FILE_INODES if regular else WALK_INODES
        blocks = RANGE_BLOCKS if ranges else FILE_BLOCKS if regular else WALK_BLOCKS
        sizes = FILE_SIZES if regular and not ranges else (4096,)*4
        require(len(dirs) == 4 and tuple(d["inode"] for d in dirs) == inodes and
                tuple(d["block"] for d in dirs) == blocks and tuple(d["size"] for d in dirs) == sizes and
                all(stat.S_ISDIR(d["mode"]) for d in dirs), "Invalid directory reference")
        expected.append("air62-ssd-descriptors: groups=902 validated=yes")
        for depth, directory in enumerate(dirs):
            if ranges and depth == 2:
                expected.append(("air62-ssd-parent: depth=2 inode={inode} mode={mode} size={size} "
                                 "block={block}").format(**directory))
                continue
            require(directory["links"] >= 2 and 0 <= directory["entries"] <= 1024 and
                    re.fullmatch("[0-9a-f]{64}", directory["sha256"]), "Invalid directory listing")
            expected.append(("air62-ssd-directory: depth={depth} inode={inode} mode={mode} links={links} "
                             "size={size} block={block} entries={entries} sha256={sha256}").format(
                                 depth=depth, **directory))
        file_commands = 0
        if regular:
            targets = RANGE_FILES if ranges else FILES
            require(baseline.get("regular_files") == targets, "Invalid Ubuntu regular file reference")
            for item in targets:
                if ranges:
                    runs = item["runs"]
                    mapped = sum(run[2] for run in runs)
                    expected.append(f"air62-ssd-map: runs={len(runs)} mapped={mapped} holes={item['blocks']-mapped}")
                expected.append(("air62-ssd-regular: name={name} inode={inode} bytes={size} first={first} "
                                 "blocks={blocks} sha256={sha256}").format(**item))
            expected.append("air62-ssd-files: verified=3 released=yes mounted=no replay=no")
            io = re.findall(r"(?m)^air62-ssd-file-io: commands=([0-9]{1,4}) completed=3$", receipt)
            lower, upper = (1257, 3000) if ranges else (13, 95)
            require(len(io) == 1 and lower <= int(io[0]) <= upper, "Unexpected file command count")
            file_commands = int(io[0])
            expected.append(f"air62-ssd-file-io: commands={file_commands} completed=3")
        else:
            expected.append("air62-ssd-walk: released=yes mounted=no replay=no")
        counts = re.findall(r"(?m)^air62-ssd-walk-io: super=1 metadata=([0-9]{1,4})$", receipt)
        require(len(counts) == 1 and 121 <= int(counts[0]) <= 3000-file_commands, "Unexpected metadata command count")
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
    if browse:
        if standard:
            result.update(launches=launches, exits=exits, desktop_us=elapsed_us)
        if automatic:
            result.update(desktop_us=int(durations[0]), listed=listed)
        if health:
            result.update(smart=smart, performance=perf)
        elif general:
            result.update(demand=demand)
        if desktop_trial and not health:
            result.update(links=links)
            if automatic:
                result.update(doc_entries=docs)
        if readiness is not None:
            result.update(readiness=readiness)
        result.update(idle_notification=idle, console_bytes=console, desktop_bytes=desktop, file_commands=commands,
                      metadata_commands=int(counts[0]), files=[] if health else FILES + RANGE_FILES)
    if walk:
        result.update(directories=dirs, groups=902, metadata_commands=int(counts[0]))
    if regular:
        result.update(regular_files=targets, file_commands=file_commands)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    reference = commands.add_parser("reference", help="temporarily unmount and restore Ubuntu EFI")
    reference.add_argument("disk", type=Path)
    check = commands.add_parser("check")
    check.add_argument("--home", choices=("trial","daily","scanout","backing","ggtt","map","flip","motion","present","wifi","saved"), help="verify the Air6,2 Home profile")
    check.add_argument("--standard", action="store_true", help="require the attended Air6,2 desktop, exits and full shutdown proof")
    check.add_argument("--session", action="store_true", help="require integrated read-only desktop and full shutdown proof")
    check.add_argument("--require-baseline", action="store_true", help="require pre-command link and busy history")
    check.add_argument("--require-completion", action="store_true", help="verify the last DMA read against shutdown")
    check.add_argument("--require-snapshot", action="store_true", help="require shutdown register samples")
    check.add_argument("--require-readiness", action="store_true", help="require bounded shutdown evidence")
    check.add_argument("baseline", type=Path)
    check.add_argument("receipt", type=Path)
    check.add_argument("release")
    check.add_argument("volume")
    for command in (reference, check):
        command.add_argument("--health", action="store_true", help="use lazy desktop references and SMART/read evidence")
        command.add_argument("--partition", action="store_true", help="require the v2 GPT and EFI partition proof")
        command.add_argument("--fat32", action="store_true", help="require the v3 EFI directory and file proof")
        command.add_argument("--ext4", action="store_true", help="require the v4 Ubuntu superblock proof")
        command.add_argument("--walk", action="store_true", help="require the v5 directory walk")
        command.add_argument("--files", action="store_true", help="require the v6 regular file proof")
        command.add_argument("--desktop", action="store_true", help="require regular SSD desktop and link resolution")
        command.add_argument("--general", action="store_true", help="require on-demand public ext4 reads")
        command.add_argument("--auto", action="store_true", help="require automatic desktop trial")
        command.add_argument("--browse", action="store_true", help="require console and desktop VFS reads")
        command.add_argument("--ranges", action="store_true", help="require the v7 extent and hole proof")
    args = parser.parse_args()
    if args.health and (not args.desktop or args.auto or (args.action=="check" and not args.standard)):
        parser.error("--health requires the attended desktop and --standard when checking")
    if args.desktop and not args.general:
        parser.error("--desktop requires --general")
    if args.general and not args.browse:
        parser.error("--general requires --browse")
    if args.auto and not args.browse:
        parser.error("--auto requires --browse")
    if args.browse and (not args.ext4 or args.walk):
        parser.error("--browse requires --ext4 without --walk")
    if args.ranges and not args.files:
        parser.error("--ranges requires --files")
    if args.files and not args.walk:
        parser.error("--files requires --walk")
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
        if args.browse and not args.health:
            if args.general:
                result["demand"] = demand_reference()
            if args.desktop:
                result.update(desktop_reference())
            result.update(files_reference(True))
            result["licenses"] = files_reference(False)["regular_files"]
        elif args.files:
            result.update(files_reference(args.ranges))
        elif args.walk:
            result["directories"] = walk_reference()
    else:
        result = compare_receipt(args.receipt.read_text(), args.release, args.volume,
                                 json.loads(args.baseline.read_text()), partition=args.partition, fat=args.fat32,
                                 ext4=args.ext4, walk=args.walk, regular=args.files, ranges=args.ranges, browse=args.browse, automatic=args.auto, general=args.general,
                                 desktop_trial=args.desktop, require_readiness=args.require_readiness,
                                 require_snapshot=args.require_snapshot, require_completion=args.require_completion,
                                 require_baseline=args.require_baseline, session=args.session, standard=args.standard, health=args.health, home=args.home)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
