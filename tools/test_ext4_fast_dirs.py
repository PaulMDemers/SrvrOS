"""Directory allocation and HTree changes during ext4 fast recovery."""
import argparse
from pathlib import Path
import struct
import tempfile

from test_ext3_data import crc32c
from test_ext4 import clean, debugfs
from test_ext4_fast import entry, fixture, tlv, verify
from test_ext4_links import indexed, root_count
from test_ext_recovery import fc_area, independent, mount


def number(disk, path):
    return int(debugfs(disk, "stat "+path).split()[1])


def install(disk, block, records):
    header, end, _ = fc_area(disk, block)
    body = tlv(9, struct.pack("<II", 0, 17))
    for record in records:
        room = block-len(body)%block
        if len(record)+12 > room:
            body += tlv(7, bytes(room-4))
        body += record
    body += struct.pack("<HHI", 8, block-len(body)%block-4, 17)
    body += struct.pack("<I", crc32c(body, 0))
    image = bytearray(disk.read_bytes())
    image[1120] |= 4
    struct.pack_into("<I", image, 2044, crc32c(image[1024:2044]))
    image[header+43] |= 32
    struct.pack_into(">II", image, header+24, 17, 1)
    for i in range(0, len(body), block):
        pos = int(debugfs(disk, f"bmap <8> {end+1+i//block}"))*block
        assert pos
        image[pos:pos+block] = body[i:i+block].ljust(block, b"\0")
    # Terminate this log even when replacing a longer previous log.
    stop = end+1+(len(body)+block-1)//block
    pos = int(debugfs(disk, f"bmap <8> {stop}"))*block
    assert pos
    image[pos:pos+block] = bytes(block)
    disk.write_bytes(image)


def name(i):
    return f"split-{i:0240d}"


def split_image(tree, disk, interior=False):
    # Fill every leaf and the selected index level. The first insertion
    # must promote a full root or split its full interior child.
    indexed(tree, disk, 1024, names=4*(126 if interior else 123), fast=True)
    parent, child = number(disk, "/index"), number(disk, "/Hello")
    records = [entry(4, parent, child, name(i)) for i in range(1, 17)]
    records += [entry(5, parent, child, name(2)), entry(4, parent, child, "recovered")]
    install(disk, 1024, records)
    return records


def check_split(disk):
    clean(disk)
    tree = debugfs(disk, "htree_dump /index")
    assert b"Indirect levels: 1" in tree and root_count(tree) == 2
    assert debugfs(disk, "cat /index/recovered") == b"hello"
    for i in range(1, 17):
        path = "/index/"+name(i)
        if i == 2:
            assert not debugfs(disk, "stat "+path)
        else:
            assert debugfs(disk, "cat "+path) == b"hello"


def reject(driver, disk, block, records, op):
    install(disk, block, records)
    before = disk.read_bytes()
    assert mount(driver, disk, "ext4", "reject", op) == (0, 0)
    assert disk.read_bytes() == before


def exercise(driver, disk, op, check, all_writes=False):
    def run(mode, at=0, code=0):
        return mount(driver, disk, "ext4", mode, op, at, code)

    image = disk.read_bytes()
    run("orphan-ro")
    after, writes, flushes = run("replay-ok")
    assert flushes == 6  # One promoted transaction, including checkpoint.
    check(disk)
    assert run("replay-ok") == (after, 0, 0)
    disk.write_bytes(image)
    run("replay-flush-cut", 3, 78)
    independent(disk)
    check(disk)
    for mode, count, code in [("flush-cut", flushes, 78), ("flush", flushes, 0),
                              ("cut", writes, 77), ("tear", writes, 79), ("write", writes, 0)]:
        points = range(1, count+1) if all_writes or "flush" in mode else (1, count//2, count)
        for at in points:
            disk.write_bytes(image)
            run("replay-"+mode, at, code)
            run("replay-ok")
            check(disk)


def linear(driver, folder, block):
    disk = folder/"disk"
    _, records, _, _, fresh = fixture(folder/"tree", disk, block)
    child, nested = number(disk, "/Hello"), number(disk, "/nested")
    # Alternate three directories to fragment their new allocations. At 1 KiB
    # all grow past twelve blocks and require external extent nodes.
    for i in range(1, 43):
        for parent in (fresh+1, nested, 2):
            records.append(entry(4, parent, child, name(i)))
    if block == 1024:
        # A snapshot taken after growth reports the final directory size.
        snapshot = bytearray(records[7])
        struct.pack_into("<I", snapshot, 12, 14*block)
        records[7] = snapshot
        wrong = bytearray(snapshot)
        struct.pack_into("<I", wrong, 12, 15*block)
        reject(driver, disk, block, records+[wrong], "unlink")
    reject(driver, disk, block, records+[records[-1]], "unlink")
    install(disk, block, records)

    def check(disk):
        verify(disk, block)
        for parent in ("/box", "/nested", ""):
            if block == 1024:
                assert b"(ETB0)" in debugfs(disk, "stat "+(parent or "/"))
            for i in (1, 42):
                assert debugfs(disk, "cat "+parent+"/"+name(i)) == b"hello"

    exercise(driver, disk, "unlink", check)
    if block == 1024:
        # Grow an already fragmented directory again. The old extent
        # block must be retired and the new subdirectory adds a parent link.
        ino = int(debugfs(disk, "ffi").split()[-1])
        snapshot = bytearray(records[7])
        struct.pack_into("<I", snapshot, 4, ino)
        struct.pack_into("<I", snapshot, 12, block)
        install(disk, block, [snapshot, entry(3, fresh+1, ino, name(43))])
        mount(driver, disk, "ext4", "replay-ok", "unlink")
        check(disk)
        assert b"Type: directory" in debugfs(disk, "stat /box/"+name(43))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for interior in (False, True):
        with tempfile.TemporaryDirectory() as tmp:
            disk = Path(tmp)/"disk"
            records = split_image(Path(tmp)/"tree", disk, interior)
            reject(args.driver, disk, 1024, records+[records[-1]], "indexed-link")
            install(disk, 1024, records)
            exercise(args.driver, disk, "indexed-link", check_split)
            print(f"ext4 fast commit HTree split interior={interior} PASS", flush=True)
    for block in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory() as tmp:
            linear(args.driver, Path(tmp), block)
            print(f"ext4 fast commit linear directory growth {block} PASS", flush=True)
