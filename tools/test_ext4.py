"""Read-only ext4 integration on disposable e2fsprogs images."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext3_data import crc32c


def debugfs(disk, command, write=False):
    return subprocess.check_output(["debugfs", *(["-w"] if write else []), "-R", command, disk],
                                   stderr=subprocess.DEVNULL)


def clean(disk):
    subprocess.run(["e2fsck", "-fn", disk], check=True, capture_output=True)


def fragmented(root, disk, block, options):
    with (root/"fragmented").open("wb") as f:
        for i in range(17):
            f.write(bytes([i+1 if i%2 == 0 else 0])*block)
    # Enough disjoint extents to require a second level of index blocks.
    if block == 1024:
        with (root/"deep").open("wb") as f:
            for i in range(1600):
                f.write(bytes([i%253+1 if i%2 == 0 else 0])*block)
    disk.unlink()
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", str(block), "-g", "4096",
                    "-d", root, "-O", options, disk, "32M"], check=True)
    debugfs(disk, "fallocate /sparse 4 5", True)
    physical = int(debugfs(disk, "bmap /sparse 4").split()[0])
    assert physical and b"[u]" in debugfs(disk, "stat /sparse")
    # Unwritten extents must never expose bytes left by a previous owner.
    with disk.open("r+b") as f:
        f.seek(physical*block)
        f.write(b"X"*block)
    assert b"(ETB0)" in debugfs(disk, "stat /fragmented")
    if block == 1024:
        assert b"(ETB1)" in debugfs(disk, "stat /deep")
    clean(disk)


def check(driver, folder, block):
    disk, root = folder/"volume.img", folder/"tree"
    create(root, disk, block, kind="ext4")

    def attempt(mode, **env):
        before = hashlib.sha256(disk.read_bytes()).digest()
        subprocess.run([driver, disk, mode, str(block), "ext4"], check=True, env={**os.environ, **env})
        assert hashlib.sha256(disk.read_bytes()).digest() == before

    attempt("read")
    for checksums in (True, False):
        options = ("metadata_csum,64bit" if checksums else "^metadata_csum,^metadata_csum_seed")
        fragmented(root, disk, block, options)
        attempt("extents")
        original = disk.read_bytes()

        def u32(offset):
            return struct.unpack_from("<I", original, offset)[0]

        desc = max(2048, block)
        table = u32(desc+8)*block
        stride = struct.unpack_from("<H", original, 1024+88)[0]
        directory = u32(table+stride+60)*block
        pos = directory
        files = {}
        while pos < directory+block:
            ino, length, size = struct.unpack_from("<IHB", original, pos)
            assert length
            files[original[pos+8:pos+8+size]] = table+(ino-1)*stride
            pos += length
        file = files[b"fragmented"]
        leaf = u32(file+56)*block
        assert original[leaf:leaf+2] == bytes.fromhex("0af3")
        journal = int(debugfs(disk, "bmap <8> 0"))*block
        if checksums and u32(1024+92)&4096:
            orphan = int(debugfs(disk, f"bmap <{u32(1024+640)}> 0"))*block
        attempt("reject", SRVROS_FAIL_READ_OFFSET=str(leaf))

        def reject(name, offset, data, repair=False):
            changed = bytearray(original)
            changed[offset:offset+len(data)] = data
            assert changed != original, name
            if repair and checksums:
                struct.pack_into("<I", changed, 2044, crc32c(changed[1024:2044]))
            disk.write_bytes(changed)
            try:
                attempt("reject")
            except subprocess.CalledProcessError as error:
                raise AssertionError((block, name)) from error

        reject("dirty", 1024+58, bytes(2), True)
        reject("needs recovery", 1024+96, struct.pack("<I", u32(1120)|4), True)
        reject("high block count", 1024+336, b"\x01", True)
        reject("bigalloc", 1024+100, struct.pack("<I", u32(1124)|512), True)
        reject("journal has pending records", journal+28, bytes.fromhex("00000001"))
        if checksums:
            # Damage checksum fields independently of structural checks.
            for offset in [2044, desc+30, table+stride+124, directory+block-1,
                           leaf+12+12*((block-12)//12), u32(desc)*block+128,
                           u32(desc+4)*block+1]:
                reject("metadata checksum", offset, bytes([original[offset]^1]))
            if u32(1024+92)&4096:
                reject("orphan file checksum", orphan+block-1, bytes([original[orphan+block-1]^1]))
        else:
            # Exercise structural defenses without a checksum failure masking them.
            reject("bad magic", leaf, bytes(2))
            reject("depth", file+46, b"\x06")
            reject("empty leaf", leaf+2, bytes(2))
            reject("cycle", file+56, struct.pack("<I", file//block))
            reject("overlapping extents", leaf+24, bytes(4))
            reject("duplicate physical block", leaf+32, original[leaf+20:leaf+24])
            reject("cross-link", leaf+20, struct.pack("<I", directory//block))
            reject("high block address", leaf+18, b"\x01")
            reject("truncated extent", leaf+16, bytes(2))
            reject("bad directory record", directory+4, bytes(2))
            reject("indexed directory", table+stride+33, b"\x10")
            reject("unsupported inode type", files[b"Hello"]+1, b"\xa1")
        print(f"ext4 {block} metadata_csum={checksums} extents, sparse reads, integrity and refusal PASS",
              flush=True)

    fragmented(root, disk, block, "^has_journal,^64bit,^metadata_csum_seed,metadata_csum")
    attempt("extents")
    print(f"ext4 {block} 32-byte descriptors, UUID checksums and journal-free reads PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory(prefix="srvros-ext4-") as tmp:
            check(args.driver, Path(tmp), size)
