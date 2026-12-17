"""Exercise ext orphan cleanup and wide JBD recovery on disposable images."""
import argparse
import os
import re
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext3_data import configure, crc32c
from test_ext3_revokes import MAGIC, layout
from test_ext4 import clean, debugfs


def detach(disk, name):
    ino = int(debugfs(disk, "stat "+name).split()[1])
    debugfs(disk, "unlink "+name, True)
    debugfs(disk, f"set_inode_field <{ino}> links_count 0", True)
    return ino


def chain(disk, numbers):
    for ino, following in zip(numbers, numbers[1:]):
        debugfs(disk, f"set_inode_field <{ino}> dtime @{following}", True)
    debugfs(disk, f"set_super_value last_orphan {numbers[0]}", True)


def orphan_file(disk, block, numbers, active=True):
    with disk.open("r+b") as f:
        f.seek(1024)
        sb = bytearray(f.read(1024))
        ino, = struct.unpack_from("<I", sb, 640)
        assert ino
        physical = int(debugfs(disk, f"bmap <{ino}> 0"))
        assert physical
        f.seek(physical*block)
        page = bytearray(f.read(block))
        assert page[-8:-4] == bytes.fromhex("04ca100b")
        struct.pack_into("<"+"I"*len(numbers), page, 0, *numbers)
        # Fresh mke2fs orphan inode has generation zero and a UUID seed.
        seed = sb[104:120]+struct.pack("<IIQ", ino, 0, physical)
        assert crc32c(seed+bytes(block-8)) == int.from_bytes(page[-4:], "little")
        struct.pack_into("<I", page, block-4, crc32c(seed+page[:-8]))
        f.seek(physical*block)
        f.write(page)
        if active:
            sb[102] |= 1
            struct.pack_into("<I", sb, 1020, crc32c(sb[:1020]))
            f.seek(1024)
            f.write(sb)
    return physical


def check(driver, folder, kind, block, modern):
    disk = folder/"disk"
    tree = folder/"tree"
    create(tree, disk, block, kind=kind)
    if modern:
        disk.unlink()
        subprocess.run(["mke2fs", "-q", "-F", "-t", kind, "-b", str(block), "-g", "4096",
                        "-O", "orphan_file,metadata_csum,^metadata_csum_seed", "-d", tree, disk, "32M"], check=True)
    original = disk.read_bytes()
    victims = [detach(disk, path) for path in ("/hello", "/data", "/nested/empty")]
    base = disk.read_bytes()

    def run(mode, at=0, code=0):
        p = subprocess.run([driver, disk, mode, str(at), "unlink", kind], stdout=subprocess.PIPE)
        assert p.returncode == code, (kind, block, modern, mode, at, p.returncode)
        return tuple(map(int, p.stdout.split()))

    if modern:
        orphan_file(disk, block, victims)
    else:
        chain(disk, victims)
    pending = disk.read_bytes()
    run("orphan-ro")
    assert disk.read_bytes() == pending
    trace = subprocess.check_output([driver, disk, "replay-ok", "0", "unlink", kind],
                                    env=dict(os.environ, SRVROS_TRACE_WRITES="1"))
    after, writes, flushes = map(int, trace.splitlines()[-1].split())
    touched = {(int(pos), int(size)) for pos, size in re.findall(rb"offset=(\d+) bytes=(\d+)", trace)}
    assert touched
    assert after and writes and flushes
    assert run("replay-ok") == (1, 0, 0)
    clean(disk)
    for ino in victims:
        assert b"not in use" in debugfs(disk, f"testi <{ino}>")

    def restore():
        with disk.open("r+b") as f:
            for pos, size in touched:
                f.seek(pos)
                f.write(pending[pos:pos+size])

    restore()
    run("replay-flush-cut", 4, 78)
    result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
    assert result.returncode in (0, 1), result
    clean(disk)
    disk.write_bytes(pending)

    for mode, count, code in [("cut", writes, 77), ("tear", writes, 79), ("write", writes, 0),
                              ("flush-cut", flushes, 78), ("flush", flushes, 0)]:
        for at in range(1, count+1):
            restore()
            run("replay-"+mode, at, code)
            assert run("replay-ok")[0] == 1, (kind, block, modern, mode, at)
            clean(disk)

    def reject():
        before = disk.read_bytes()
        assert run("reject") == (0, 0) and disk.read_bytes() == before

    if kind == "ext3":
        # Simulate an incoming committed transaction introducing the head.
        # A corrupt post-replay chain must fail before checkpoint writes.
        disk.write_bytes(pending)
        _, journal = layout(disk, block)
        image = bytearray(pending)
        home = 1024//block
        image[1120] |= 4
        struct.pack_into(">II", image, journal[0]*block+24, 17, 1)
        descriptor = struct.pack(">IIIII", MAGIC, 1, 17, home, 8)+image[1128:1144]
        for slot, data in zip(journal[1:], [descriptor, image[home*block:(home+1)*block],
                                            struct.pack(">III", MAGIC, 2, 17), b""]):
            image[slot*block:(slot+1)*block] = data.ljust(block, b"\0")
        struct.pack_into("<I", image, 1024+232, 0)
        disk.write_bytes(image)
        run("replay-flush-cut", 3, 78)
        assert run("replay-ok")[0] == 1
        clean(disk)
        struct.pack_into("<I", image, journal[2]*block+1024%block+232, 8)
        disk.write_bytes(image)
        reject()

    disk.write_bytes(original)
    linked = int(debugfs(disk, "stat /hello").split()[1])
    if modern:
        orphan_file(disk, block, [linked])
    else:
        chain(disk, [linked])
    reject()
    for invalid in (victims[0], 8, 0xffffffff, int(debugfs(disk, "stat /Hello").split()[1])):
        disk.write_bytes(base)
        if modern:
            orphan_file(disk, block, victims+[invalid])
        else:
            chain(disk, victims+[invalid])
        reject()
    disk.write_bytes(pending)
    debugfs(disk, f"set_inode_field <{victims[0]}> flags "+("0x80010" if kind == "ext4" else "0x10"), True)
    reject()
    if kind == "ext3":
        disk.write_bytes(pending)
        live = int(debugfs(disk, "bmap /Hello 0"))
        debugfs(disk, f"set_inode_field <{victims[0]}> block[0] {live}", True)
        reject()
    if modern:
        disk.write_bytes(original)
        orphan_file(disk, block, [])
        run("orphan-ro")
        assert run("replay-ok")[0] == 0
        assert run("replay-ok") == (0, 0, 0)
        clean(disk)
        disk.write_bytes(base)
        chain(disk, victims[:2])
        orphan_file(disk, block, victims[2:])
        assert run("replay-ok")[0] == 1
        clean(disk)
        disk.write_bytes(base)
        physical = orphan_file(disk, block, victims, False)
        reject()
        disk.write_bytes(pending)
        with disk.open("r+b") as f:
            f.seek(physical*block+4)
            f.write(bytes(4))
        reject()
    print(f"{kind} {block} orphan {'file' if modern else 'chain'} recovery and fault injection PASS", flush=True)


def wide(driver, folder, version):
    disk = folder/"disk"
    block = 1024
    create(folder/"tree", disk, block, kind="ext3")
    journal = configure(disk, block, version, revoke=True, full=False)
    with disk.open("r+b") as f:
        f.seek(journal[0]*block)
        header = bytearray(f.read(1024))
        header[43] |= 2
        if version >= 2:
            header[252:256] = bytes(4)
            struct.pack_into(">I", header, 252, crc32c(header))
        f.seek(journal[0]*block)
        f.write(header)

    def run(mode, at=0, code=0):
        p = subprocess.run([driver, disk, mode, str(at), "batch", "ext3"], stdout=subprocess.PIPE)
        assert p.returncode == code, (version, mode, at, p.returncode)
        return tuple(map(int, p.stdout.split()))

    run("flush-cut", 19, 78)
    pending = disk.read_bytes()
    revoke = pending.index(bytes.fromhex("c03b399800000005"))
    assert run("replay-ok")[0] == 6
    clean(disk)
    disk.write_bytes(pending)
    result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
    assert result.returncode in (0, 1), result
    clean(disk)
    assert debugfs(disk, "cat /data") == b"lower"
    for offset in (journal[1]*block+20, revoke+16):
        damaged = bytearray(pending)
        damaged[offset] = 1
        disk.write_bytes(damaged)
        assert run("reject") == (0, 0) and disk.read_bytes() == damaged
    print(f"ext3 wide tags and revokes, checksum version {version} PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for version in range(4):
        with tempfile.TemporaryDirectory() as tmp:
            wide(args.driver, Path(tmp), version)
    for block in (1024, 2048, 4096):
        for kind, modern in [("ext3", False), ("ext4", False), ("ext4", True)]:
            with tempfile.TemporaryDirectory() as tmp:
                check(args.driver, Path(tmp), kind, block, modern)
