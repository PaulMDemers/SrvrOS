"""Combine active orphan tracking with ext4 fast and full journal records."""
import argparse
import os
import re
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext3_data import crc32c
from test_ext4 import clean, debugfs
from test_ext4_fast import add, entry, full_ring, tlv
from test_ext4_fast_dirs import exercise, install, number, reject
from test_ext_orphans import chain, detach, orphan_file
from test_ext_recovery import fc_area, mount


def prefix(disk, block):
    # Publish the orphan markers in a committed superblock only. The home
    # superblock by itself does not account for the disconnected inodes.
    header, _, _ = fc_area(disk, block)
    desc, page, node, commit = [block*int(debugfs(disk, f"bmap <8> {i}")) for i in (1, 2, 3, 4)]
    # A committed extent leaf is needed to validate the starting tree,
    # then retired in full by the interrupted truncation.
    leaves = re.findall(rb"\(ETB\d+\):(\d+)", debugfs(disk, "stat /partial"))
    assert len(leaves) > 1
    retired = int(leaves[-1])
    image = bytearray(disk.read_bytes())
    home = 1024//block
    struct.pack_into(">I", image, header+24, 16)
    struct.pack_into(">IIIII", image, desc, 0xc03b3998, 1, 16, home, 0)
    image[desc+20:desc+36] = image[header+48:header+64]
    struct.pack_into(">II", image, desc+36, retired, 10)  # SAME_UUID | LAST
    image[node:node+block] = image[retired*block:(retired+1)*block]
    image[retired*block:(retired+1)*block] = bytes(block)
    image[page:page+block] = image[home*block:(home+1)*block]
    struct.pack_into(">III", image, commit, 0xc03b3998, 2, 16)
    image[1126] &= ~1
    struct.pack_into("<I", image, 1024+232, 0)
    struct.pack_into("<I", image, 2044, crc32c(image[1024:2044]))
    disk.write_bytes(image)
    return retired


def combined(tree, disk, block, tracking="both"):
    tree.mkdir()
    for name, data in [("Hello", b"hello"), ("hello", b"lower"), ("gone", b"old"),
                       ("victim", b"discard"*block), ("empty", b"")]:
        (tree/name).write_bytes(data)
    # Retain the first few extents, trim an external boundary node and
    # release the rest. Both names must keep the same live data.
    (tree/"partial").write_bytes((b"a"*block+bytes(block))*360)
    os.link(tree/"partial", tree/"alias")
    features = "fast_commit,metadata_csum,^metadata_csum_seed,"
    features += "^orphan_file" if tracking == "chain" else "orphan_file"
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", str(block), "-O", features,
                    "-I", "256", "-d", tree, disk, "64M"], check=True)
    clean(disk)
    fresh = int(debugfs(disk, "ffi").split()[-1])
    data = int(debugfs(disk, "ffb").split()[-1])
    hello, gone, partial = [number(disk, p) for p in ("/Hello", "/gone", "/partial")]
    occupied = int(debugfs(disk, "bmap /victim 0"))
    tail = int(debugfs(disk, "bmap /partial 12"))
    assert tail and occupied and b"(ETB0)" in debugfs(disk, "stat /partial")
    with disk.open("r+b") as f:
        f.seek(max(block, 2048)+8)
        table = int.from_bytes(f.read(4), "little")
        f.seek(table*block+(hello-1)*256)
        raw = bytearray(f.read(256))
        raw = raw[:128+struct.unpack_from("<H", raw, 128)[0]]
        f.seek(data*block)
        f.write(b"saved".ljust(block, b"\0"))
    victims = [detach(disk, "/victim"), detach(disk, "/empty")]
    debugfs(disk, f"set_inode_field /partial size {12*block+5}", True)
    # Give the linked inode a nonzero next pointer on the classic chain.
    tracked = [partial]+victims
    if tracking != "file":
        chain(disk, tracked if tracking == "chain" else victims)
    orphan = None
    if tracking != "chain":
        orphan = orphan_file(disk, block, tracked if tracking == "file" else [partial])

    records = [tlv(6, struct.pack("<I", fresh)+raw), add(fresh, 0, data),
               entry(3, 2, fresh, "new"), entry(5, 2, gone, "gone")]
    struct.pack_into("<H", raw, 0, 0o100604)
    metadata = tlv(6, struct.pack("<I", hello)+raw)
    install(disk, block, records)
    retired = None
    if tracking == "both":
        retired = prefix(disk, block)
    elif tracking == "file":
        # The promoted transaction and journal tail use v3 checksums.
        header, _, _ = fc_area(disk, block)
        with disk.open("r+b") as f:
            f.seek(header)
            sb = bytearray(f.read(1024))
            sb[43] |= 19
            sb[80] = 4
            struct.pack_into(">I", sb, 252, 0)
            struct.pack_into(">I", sb, 252, crc32c(sb))
            f.seek(header)
            f.write(sb)

    def verify(path, structural=True):
        clean(path)
        for ino in victims:
            assert b"not in use" in debugfs(path, f"testi <{ino}>")
        for name in ("/partial", "/alias"):
            assert debugfs(path, "cat "+name) == (b"a"*block+bytes(block))*6+b"aaaaa"
        if structural:
            assert debugfs(path, "cat /new") == b"saved"
            assert not debugfs(path, "stat /gone")
        else:
            assert b"0604" in debugfs(path, "stat /Hello")
        with path.open("rb") as f:
            f.seek(tail*block+5)
            assert f.read(block-5) == bytes(block-5)
            f.seek(1024)
            sb = f.read(1024)
            assert not sb[102] & 1 and not any(sb[232:236])
            if retired:
                f.seek(retired*block)
                assert f.read(block) == bytes(block)
            if orphan:
                f.seek(orphan*block)
                assert not any(f.read(block-8))

    return verify, records, metadata, victims[0], occupied, orphan


def check(driver, folder, block, tracking):
    disk = folder/"disk"
    verify, records, metadata, victim, occupied, orphan = combined(folder/"tree", disk, block, tracking)
    pending = disk.read_bytes()
    if tracking == "chain":
        full_ring(driver, disk, block)
        disk.write_bytes(pending)
    if tracking != "both":
        reject(driver, disk, block, records+[entry(4, 2, victim, "conflict")], "unlink")
        fresh = struct.unpack_from("<I", records[0], 4)[0]
        reject(driver, disk, block, records+[add(fresh, 0, occupied)], "unlink")
        install(disk, block, [metadata])
        mount(driver, disk, "ext4", "replay-flush-cut", "unlink", 3, 78)
        # After publication only the checkpoint and flag barriers remain.
        # A separate cleanup transaction would require additional flushes.
        assert mount(driver, disk, "ext4", "replay-ok", "unlink")[2] == 3
        verify(disk, False)
    if orphan:
        corrupt = bytearray(pending)
        corrupt[(orphan+1)*block-1] ^= 1
        disk.write_bytes(corrupt)
        assert mount(driver, disk, "ext4", "reject", "unlink") == (0, 0)
        assert disk.read_bytes() == corrupt
    disk.write_bytes(pending)
    exercise(driver, disk, "unlink", verify, all_writes=block == 1024 and tracking == "both")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size, mode in [(1024, "chain"), (1024, "file"), (1024, "both"), (2048, "both"), (4096, "both")]:
        with tempfile.TemporaryDirectory() as tmp:
            check(args.driver, Path(tmp), size, mode)
            print(f"ext4 {size} fast commit and {mode} orphan cleanup PASS", flush=True)
