"""Verify the native Air6,2 superblock probe on a disposable sparse filesystem."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from air62_ssd_probe import EXT4, ext4_metadata
from test_ext3_data import crc32c
from test_ext4 import clean, debugfs
from test_ext4_links import indexed


def exercise_walk(driver, image):
    commands = "mkdir /usr\nmkdir /usr/local\nmkdir /usr/local/bin\nmkdir /ignored\nsymlink /alias /usr\n"
    subprocess.run(["debugfs", "-w", image], input=commands, check=True, capture_output=True, text=True)

    def check(passes, path=None, fault=None):
        env = dict(os.environ)
        if path is not None:
            env["SRVROS_INSPECT_PATH"] = path
        if fault is not None:
            env["SRVROS_FAIL_READ_OFFSET"] = str(fault)
        return subprocess.check_output([driver, image, "walk-pass" if passes else "walk-fail"],
                                       env=env, text=True).splitlines()

    def block(path):
        result = subprocess.check_output(["debugfs", "-R", f"blocks {path}", image], stderr=subprocess.DEVNULL)
        return int(result.strip())

    rows = check(True)
    assert rows[3] == "air62-ssd-descriptors: groups=902 validated=yes"
    for depth, path in enumerate(("/", "/usr", "/usr/local", "/usr/local/bin")):
        listing = subprocess.check_output(["debugfs", "-R", f"ls -lp {path}", image],
                                          stderr=subprocess.DEVNULL).splitlines()
        records = {}
        for line in listing:
            if not line:
                continue
            _, ino, mode, _, _, name, *_ = line.split(b"/")
            if name == b".":
                number = int(ino)
            elif name != b"..":
                kind = 7 if mode.startswith(b"12") else 2
                records[name] = struct.pack("<IBB", int(ino), kind, len(name)) + name
        digest = hashlib.sha256(b"".join(records[n] for n in sorted(records))).hexdigest()
        links = 2 + sum(rec[4] == 2 for rec in records.values())
        assert rows[4+depth] == (f"air62-ssd-directory: depth={depth} inode={number} mode=16877 links={links} "
                                 f"size=4096 block={block(path)} entries={len(records)} sha256={digest}")
    check(True, fault=block("/ignored") * 4096)
    check(False, "/ignored", block("/ignored") * 4096)
    check(True, "/usr", block("/usr/local") * 4096)
    for path in ("relative", "/alias", "/usr/../usr", "/usr//local", "/missing", "/usr/"):
        check(False, path)
    with image.open("r+b", buffering=0) as f:
        f.seek(4096)
        bitmap, inode_map, table = struct.unpack("<III", f.read(12))
        for offset in (4096 + 901 * 64 + 30, bitmap * 4096, inode_map * 4096,
                       table * 4096 + 256 + 124, block("/") * 4096 + 4095,
                       block("/usr/local/bin") * 4096 + 4095):
            f.seek(offset)
            original = f.read(1)
            f.seek(offset)
            f.write(bytes([original[0] ^ 1]))
            check(False)
            f.seek(offset)
            f.write(original)
    check(True)
    print("Air6,2 ext4 walk: PASS all groups, verified path only, sorted listings and corruption refusal")


def files(driver, image, path, name, passes=True, **options):
    env = dict(os.environ, SRVROS_INSPECT_PATH=path, SRVROS_NAME=name)
    env.update({"SRVROS_"+k: str(v) for k, v in options.items()})
    return subprocess.check_output([driver, image, "files-pass" if passes else "files-fail"],
                                   env=env, text=True).splitlines()


def expected(name, data):
    return f"{name} {len(data)} {hashlib.sha256(data).hexdigest()}"


def exercise_files(driver, image):
    path = "/usr/local/bin"
    source = image.with_suffix(".data")
    def debug(command):
        return subprocess.check_output(["debugfs", "-w", "-R", command, image],
                                       text=True, stderr=subprocess.DEVNULL)
    data = hashlib.shake_256(b"multi-window").digest(4194427)
    sparse = (b"A"*4096 + bytes(4096))*10 + b"end"
    for name, payload in (("sample", data), ("empty", b""), ("sparse", sparse)):
        source.write_bytes(payload)
        debug(f"write {source} {path}/{name}")
    debug(f"fallocate {path}/sparse 1 1")
    detail = debug(f"stat {path}/sparse")
    assert "(ETB0)" in detail and "[u]" in detail, detail
    debug(f"symlink {path}/link sample")
    debug(f"mkdir {path}/subdir")
    source.write_bytes(b"on demand")
    source.chmod(0o644)
    debug(f"write {source} {path}/subdir/public")
    debug(f"write {source} {path}/subdir/private")
    debug(f"set_inode_field {path}/subdir/private mode 0100600")
    debug(f"ln {path}/subdir/public {path}/subdir/alias")
    debug(f"set_inode_field {path}/subdir/public links_count 2")
    debug(f"mkdir {path}/locked")
    debug(f"write {source} {path}/locked/child")
    debug(f"set_inode_field {path}/locked mode 040700")
    # Use synthetic contents and arbitrary block placement on the same
    # 902-group image to exercise the physical trial's exact VFS lookups.
    for directory in ("/etc", "/usr/share", "/usr/share/distro-info", "/usr/share/common-licenses"):
        debug(f"mkdir {directory}")
    for filename in ("/etc/debian_version", "/usr/share/distro-info/devuan.csv",
                     "/usr/share/common-licenses/Artistic"):
        debug(f"write {source} {filename}")
    public = int(debug(f"blocks {path}/subdir/public").split()[0])*4096
    subprocess.run([driver, image, "general"], check=True, env=dict(os.environ, SRVROS_FAIL_READ_OFFSET=str(public)))
    result = subprocess.check_output([driver, image, "selected"], text=True)
    assert result.strip() == hashlib.sha256(data).hexdigest(), result
    assert files(driver, image, path, "sample", SECOND="sparse") == [
        expected("sample", data), expected("sparse", sparse)]
    assert files(driver, image, path, "empty") == [expected("empty", b"")]
    for name in ("", "Sample", "sample/", "subdir", "link", "..", "absent"):
        files(driver, image, path, name, False)
    offset = int(debug(f"blocks {path}/sample").split()[0])*4096
    for options in (dict(REFUSE_MAP=1), dict(REFUSE_CONTENT=1), dict(FAIL_READ_OFFSET=offset),
                    dict(SECOND="absent")):
        files(driver, image, path, "sample", False, **options)
    assert files(driver, image, path, "sparse", FAIL_READ_OFFSET=offset) == [expected("sparse", sparse)]
    # Exceed the whole-file read limit without allocating a large host buffer.
    with source.open("wb") as f:
        f.seek(2*65536)
        f.write(data[:65536])
        f.truncate(65*1024*1024+7)
    debug(f"write {source} {path}/holes")
    with source.open("rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    assert files(driver, image, path, "holes") == [f"holes {source.stat().st_size} {digest}"]
    later = int(debug(f"blocks {path}/sample").split()[40])*4096
    assert not files(driver, image, path, "sample", False, FAIL_READ_OFFSET=later)
    print("Air6,2 files: PASS sparse, unwritten, external extents, exact lengths, refusal and I/O faults")


def exercise_index_tail(driver, folder):
    # Match the two-leaf /usr/share index seen on the physical SSD.
    disk = folder / "share.img"
    indexed(folder / "share", disk, 4096, names=24)
    root = int(debugfs(disk, "bmap /index 0")) * 4096
    with disk.open("r+b") as image:
        image.seek(root)
        buf = bytearray(image.read(4096))
        assert buf[30] == 0 and struct.unpack_from("<HH", buf, 32) == (507, 2)
        assert buf[-8:-4] == bytes(4)
        checksum = int.from_bytes(buf[-4:], "little")
        # Reusing a former leaf can leave its tail marker in dx_tail.
        # CRC32C is linear. Apply just the change to the last eight bytes
        # without depending on the inode seed or the driver's CRC helper.
        marker = bytes.fromhex("0c0000de")
        image.seek(root+4088)
        image.write(marker)
        image.flush()
        files(driver, disk, "/index", "entry", False)
        checksum ^= crc32c(marker + bytes(4), 0)
        image.seek(root+4092)
        image.write(struct.pack("<I", checksum))
        image.flush()
        clean(disk)
        assert files(driver, disk, "/index", "entry") == [expected("entry", b"indexed")]
        subprocess.run([driver, disk, "selected-index"], check=True)
        subprocess.run([driver, disk, "selected-index"], check=True, env=dict(os.environ, SRVROS_REFUSE_MAP="1"))
        for pos in (40, 4088, 4092):
            image.seek(root+pos)
            original = image.read(1)
            image.seek(root+pos)
            image.write(bytes([original[0] ^ 1]))
            image.flush()
            files(driver, disk, "/index", "entry", False)
            image.seek(root+pos)
            image.write(original)
    print("Air6,2 indexed lookup: PASS retained leaf marker and checksum corruption refusal")


def exercise_desktop(driver, folder):
    root = folder / "public"
    docs = root / "docs"
    docs.mkdir(parents=True)
    for n in range(4200):
        (docs / f"row{n:04d}").touch(mode=0o644)
    (root / "seed").write_bytes(b"selected")
    (root / "private").write_bytes(b"private")
    (root / "private").chmod(0o600)
    for name, target in (("relative", "docs/row4199"), ("absolute", "/relative"),
                         ("docs/back", "../seed"), ("folder", "/docs"), ("escape", "../seed"),
                         ("slow", "./"*35+"seed"), ("loop", "cycle"), ("cycle", "loop"),
                         ("missing", "none"), ("denied", "private")):
        (root / name).symlink_to(target)
    disk = folder / "desktop.img"
    subprocess.run(["mkfs.ext4", "-F", "-q", "-b4096", "-N8192", "-d", root, disk, "64M"], check=True)
    subprocess.run(["e2fsck", "-fyD", disk], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([driver, disk, "desktop"], check=True)
    subprocess.run([driver, disk, "lazy"], check=True)


def exercise(driver):
    with tempfile.TemporaryDirectory() as folder:
        exercise_desktop(driver, Path(folder))
        image = Path(folder) / "ubuntu.img"
        with image.open("wb") as f:
            f.truncate(EXT4["blocks"] * EXT4["block_size"])
        subprocess.run(["mkfs.ext4", "-q", "-F", "-E", "nodiscard,lazy_itable_init=1,lazy_journal_init=1",
                        "-b4096", "-I256", "-N7389184", "-O", "metadata_csum_seed,orphan_file", image], check=True)
        with image.open("rb") as f:
            f.seek(1024)
            clean = f.read(1024)
        meta = ext4_metadata(clean)
        rows = subprocess.check_output([driver, image, "ext4-pass"], text=True).splitlines()
        assert rows == [
            f"air62-ssd-ext4: identity={meta['identity']} blocks=29544951 block_size=4096 inodes=7389184 inode_size=256",
            "air62-ssd-groups: blocks_per_group=32768 inodes_per_group=8192 descriptor=64 journal=8 orphan_file=12",
            "air62-ssd-features: compat=4156 incompat=8898 ro_compat=1131 state=1 last_orphan=0",
        ]
        subprocess.run([driver, image, "ext4-fail"], check=True, env=dict(os.environ, SRVROS_FAIL_READ_OFFSET="1024"))
        # Linux may set the first two flags on a mounted volume. The kernel
        # must still refuse either one, even with a correct checksum.
        for offset, mask in [(96, 4), (102, 1), (232, 1), (58, 2), (99, 128), (24, 1),
                             (56, 1), (101, 4), (1020, 1)]:
            changed = bytearray(clean)
            changed[offset] ^= mask
            if offset != 1020:
                struct.pack_into("<I", changed, 1020, crc32c(changed[:1020]))
            with image.open("r+b") as f:
                f.seek(1024)
                f.write(changed)
            subprocess.run([driver, image, "ext4-fail"], check=True, stdout=subprocess.DEVNULL)
            if offset in (96, 102):
                assert ext4_metadata(changed) == meta
            else:
                try:
                    ext4_metadata(changed)
                except ValueError:
                    continue
                raise AssertionError(f"accepted damaged reference at {offset}")
        with image.open("r+b") as f:
            f.seek(1024)
            f.write(clean)
        exercise_walk(driver, image)
        exercise_files(driver, image)
        exercise_index_tail(driver, Path(folder))
        # Exercise the same inspection API
        # through an HTree, and reject both symlinks and regular files.
        tree = Path(folder) / "indexed.img"
        indexed(Path(folder) / "tree", tree, 1024)
        assert files(driver, tree, "/index", "entry") == [expected("entry", b"indexed")]
        for path, mode in (("/index", "pass"), ("/indir", "fail"), ("/index/up", "fail"),
                           ("/index/entry", "fail")):
            subprocess.run([driver, tree, "walk-"+mode], check=True,
                           env=dict(os.environ, SRVROS_INSPECT_PATH=path))
    print("Air6,2 ext4: PASS geometry, flags, checksum, read failure, no mounts or writes")


if __name__ == "__main__":
    exercise(sys.argv[1])
