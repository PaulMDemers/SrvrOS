"""Synthetic ext4 fast commits for reparenting and symbolic links."""
import argparse
from pathlib import Path
import struct
import tempfile

from test_ext4 import clean, debugfs
from test_ext4_fast import add, entry, fixture, tlv
from test_ext4_fast_dirs import exercise, install, number, reject
from test_ext4_links import indexed
from test_ext_recovery import mount

SHORT = b"lost+found/moved/entry"
LONG = b"./"*40+b"Hello"
CHILD = "child"+"x"*240


def moves_image(tree, disk, block):
    indexed(tree, disk, block, names=36, fast=True)
    nested, index = number(disk, "/nested"), number(disk, "/index")
    short, long = number(disk, "/short"), number(disk, "/long")
    fresh = int(debugfs(disk, "ffi").split()[-1])
    data = int(debugfs(disk, "ffb").split()[-1])
    with disk.open("r+b") as f:
        f.seek(data*block)
        f.write(LONG.ljust(block, b"\0"))
        f.seek(max(block, 2048)+8)
        table = int.from_bytes(f.read(4), "little")

        def snapshot(ino, source, target):
            f.seek(table*block+(source-1)*256)
            raw = bytearray(f.read(256))
            raw = raw[:128+struct.unpack_from("<H", raw, 128)[0]]
            struct.pack_into("<I", raw, 4, len(target))
            if source == short:
                raw[40:100] = target.ljust(60, b"\0")
            return tlv(6, struct.pack("<I", ino)+raw)

        metadata = bytearray(snapshot(short, short, b"Hello"))
        struct.pack_into("<I", metadata, 8+16, 1700000000)
        inline = snapshot(fresh, short, SHORT)
        external = snapshot(fresh+1, long, LONG)

    # Interleave two moves in opposite orders and rename the moved child.
    # Linux currently falls back to full commits for directory renames.
    moves = [entry(4, index, nested, CHILD), entry(5, 2, index, "index"),
             entry(5, 2, nested, "nested"), entry(4, 11, index, "moved"),
             entry(5, index, nested, CHILD), entry(4, index, nested, "sub")]
    links = [inline, entry(3, 2, fresh, "near"), external, add(fresh+1, 0, data),
             entry(3, 2, fresh+1, "far"), entry(4, 2, short, "renamed"),
             entry(5, 2, short, "short"), entry(5, 2, long, "long")]
    install(disk, block, moves+links)
    return moves, links, nested, index, fresh, data, metadata


def check_moves(disk):
    clean(disk)
    for path in ("/nested", "/index", "/short", "/long", "/lost+found/moved/"+CHILD):
        assert not debugfs(disk, "stat "+path)
    assert debugfs(disk, "cat /lost+found/moved/sub/link") == b"hello"
    assert debugfs(disk, "cat /lost+found/moved/entry") == b"indexed"
    assert b"Root node dump" in debugfs(disk, "htree_dump /lost+found/moved")
    assert SHORT in debugfs(disk, "stat /near")
    assert b'"Hello"' in debugfs(disk, "stat /renamed")
    assert debugfs(disk, "cat /far") == LONG


def boundaries(driver, disk, links, data):
    original = disk.read_bytes()
    for length in (59, 60, 1023, 1024):
        disk.write_bytes(original)
        target = b"x"*length
        records = links[:2] if length == 59 else links[2:5]
        snapshot = bytearray(records[0])
        struct.pack_into("<I", snapshot, 12, length)
        if length == 59:
            snapshot[48:108] = target+b"\0"
        else:
            with disk.open("r+b") as f:
                f.seek(data*1024)
                f.write(target.ljust(1024, b"\0"))
        records = [snapshot]+records[1:]
        if length == 1024:
            reject(driver, disk, 1024, records, "links")
            continue
        install(disk, 1024, records)
        mount(driver, disk, "ext4", "replay-ok", "links")
        clean(disk)
        if length == 59:
            assert target in debugfs(disk, "stat /near")
        else:
            assert debugfs(disk, "cat /far") == target
    disk.write_bytes(original)


def fresh_move(driver, folder):
    disk = folder/"fresh"
    _, records, _, _, fresh = fixture(folder/"fresh-tree", disk, 1024)
    nested = number(disk, "/nested")
    records += [entry(4, nested, fresh+1, "newbox"), entry(5, 2, fresh+1, "box")]
    install(disk, 1024, records)
    mount(driver, disk, "ext4", "replay-ok", "unlink")
    clean(disk)
    assert not debugfs(disk, "stat /box")
    assert debugfs(disk, "cat /nested/newbox/moved") == b"created"


def check(driver, folder, block):
    disk = folder/"disk"
    moves, links, nested, index, fresh, data, metadata = moves_image(folder/"tree", disk, block)
    if block == 1024:
        boundaries(driver, disk, links, data)
        fresh_move(driver, folder)
    cycle = [entry(4, nested, index, "loop"), entry(5, 2, index, "index")]
    changed = bytearray(metadata)
    changed[48] = ord("h")
    reject(driver, disk, block, [changed], "links")
    reject(driver, disk, block, [changed]+links[5:7], "links")
    bad = bytearray(links[0])
    bad[48] = 0
    for invalid in [moves[:1], moves[:2], moves+[moves[-1]], moves[:1]+cycle+[moves[2]],
                    [bad, links[1]], [links[0], add(fresh, 0, data), links[1]],
                    [links[2], links[4]], [links[2], add(fresh+1, 0, data, 32769), links[4]],
                    [links[2], add(fresh+1, 0, 1), links[4]],
                    [links[2], links[3], links[3], links[4]]]:
        reject(driver, disk, block, invalid, "links")
    unterminated = bytearray(links[0])
    unterminated[48+len(SHORT)] = 1
    reject(driver, disk, block, [unterminated, links[1]], "links")
    with disk.open("r+b") as f:
        f.seek(data*block+len(LONG))
        f.write(b"x")
    reject(driver, disk, block, links[2:5], "links")
    with disk.open("r+b") as f:
        f.seek(data*block+len(LONG))
        f.write(b"\0")

    original = disk.read_bytes()
    install(disk, block, [metadata])
    mount(driver, disk, "ext4", "replay-ok", "links")
    clean(disk)
    stat = debugfs(disk, "stat /short")
    assert b'"Hello"' in stat and b"0x6553f100" in stat
    disk.write_bytes(original)
    install(disk, block, moves+links)
    exercise(driver, disk, "links", check_moves)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory() as tmp:
            check(args.driver, Path(tmp), size)
            print(f"ext4 fast commit directory moves and symlinks {size} PASS", flush=True)
