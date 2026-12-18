"""Fast records targeting a linked ext4 inode on the orphan list."""
import argparse
from pathlib import Path
import struct
import tempfile

from test_ext4 import clean, debugfs
from test_ext4_fast import add, entry, remove, tlv
from test_ext4_fast_dirs import exercise, install, number, reject
from test_ext4_fast_orphans import combined
from test_ext_recovery import fc_area, mount


def snapshot(disk, block, ino):
    with disk.open("rb") as f:
        f.seek(max(block, 2048)+8)
        table = int.from_bytes(f.read(4), "little")
        f.seek(table*block+(ino-1)*256)
        raw = bytearray(f.read(256))
    raw = raw[:128+struct.unpack_from("<H", raw, 128)[0]]
    struct.pack_into("<H", raw, 0, 0o100604)
    return bytearray(tlv(6, struct.pack("<I", ino)+raw))


def replay_image(tree, disk, block, tracking="both"):
    _, records, _, victim, occupied, orphan = combined(tree, disk, block, tracking)
    ino = number(disk, "/partial")
    old = int(debugfs(disk, "bmap /partial 12"))
    data = list(map(int, debugfs(disk, "ffb 3").split()[-3:]))
    assert data[0] == struct.unpack_from("<I", records[1], 16)[0]
    with disk.open("r+b") as f:
        f.seek(data[1]*block)
        f.write(b"changed".ljust(block, b"!"))
        f.seek(data[2]*block)
        f.write(b"x"*block)
    snap = snapshot(disk, block, ino)
    struct.pack_into("<I", snap, 12, 12*block+7)
    # Replace the partial EOF block, punch one live extent and preserve
    # an unwritten allocation. Delete through the old on-disk tail.
    changes = [remove(ino, 13, 707), remove(ino, 2, 1), add(ino, 3, data[2], 32769),
               add(ino, 12, data[1]), snap, entry(4, 2, ino, "moved"), entry(5, 2, ino, "alias")]
    install(disk, block, records+changes)
    if tracking == "both":
        header, _, _ = fc_area(disk, block)
        with disk.open("r+b") as f:
            f.seek(header+24)
            f.write(struct.pack(">I", 16))  # Committed prefix precedes fast TID 17.

    def verify(path):
        clean(path)
        expected = b"a"*block+bytes(3*block)+(b"a"*block+bytes(block))*4+b"changed"
        for name in ("/partial", "/moved"):
            assert number(path, name) == ino
            assert debugfs(path, "cat "+name) == expected
        stat = debugfs(path, "stat /partial")
        assert b"[u]" in stat and b"0604" in stat and b"(ETB0)" in stat
        assert not debugfs(path, "stat /alias")
        assert debugfs(path, "cat /new") == b"saved"
        assert b"not in use" in debugfs(path, f"testi <{victim}>")
        assert b"not in use" in debugfs(path, f"testb {old}")
        with path.open("rb") as f:
            f.seek(data[1]*block+7)
            assert f.read(block-7) == bytes(block-7)
            f.seek(1024)
            sb = f.read(1024)
            assert not sb[102] & 1 and not any(sb[232:236])
            if orphan:
                f.seek(orphan*block)
                assert not any(f.read(block-8))

    return verify, ino, occupied, old


def variants(driver, disk, block, ino, occupied, old):
    initial = disk.read_bytes()
    snap = snapshot(disk, block, ino)
    size = 12*block+5
    discarded = int(debugfs(disk, "bmap /partial 14"))
    assert discarded

    def resized(n):
        copy = snap.copy()
        struct.pack_into("<I", copy, 12, n)
        return copy

    deleted = snap.copy()
    struct.pack_into("<H", deleted, 8+26, 0)
    free = int(debugfs(disk, "ffb").split()[-1])
    for bad in ([add(ino, 0, free), deleted],[add(ino, 0, occupied), snap], [add(ino, 0, discarded), snap],
                [add(ino, 0, old), snap], [remove(ino, 13, 1), resized(size+1)],
                [remove(ino, 0, 0), snap], [entry(4, 2, ino, "broken"), snap]):
        reject(driver, disk, block, bad, "unlink")

    prefix = (b"a"*block+bytes(block))*6+b"aaaaa"
    for records, expected in [
            ([snap], prefix),
            ([entry(4, 2, ino, "another")], prefix),
            ([remove(ino, 9, 711), resized(8*block+2)], prefix[:8*block+2]),
            ([remove(ino, 0, 720), resized(0)], b""),
            ([remove(ino, 12, 708), resized(14*block)], prefix[:12*block]+bytes(2*block)),
            ([entry(5, 2, ino, "alias"), entry(5, 2, ino, "partial")], None),
            ([add(ino, 0, free), deleted, entry(5, 2, ino, "alias"),
              entry(5, 2, ino, "partial")], None)]:
        disk.write_bytes(initial)
        install(disk, block, records)
        mount(driver, disk, "ext4", "replay-ok", "unlink")
        clean(disk)
        if expected is None:
            assert b"not in use" in debugfs(disk, f"testi <{ino}>")
            assert b"not in use" in debugfs(disk, f"testb {free}")
        else:
            assert debugfs(disk, "cat /alias") == expected
            if records[0][0] == 4:
                assert debugfs(disk, "cat /another") == expected
            if records[0][0] == 6:
                assert b"0604" in debugfs(disk, "stat /partial")
    disk.write_bytes(initial)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size, mode in [(1024, "chain"), (1024, "file"), (1024, "both"), (2048, "both"), (4096, "both")]:
        with tempfile.TemporaryDirectory() as tmp:
            disk = Path(tmp)/"disk"
            verify, ino, occupied, old = replay_image(Path(tmp)/"tree", disk, size, mode)
            if mode != "both":
                variants(args.driver, disk, size, ino, occupied, old)
            exercise(args.driver, disk, "unlink", verify, all_writes=size == 1024 and mode == "both")
            print(f"ext4 {size} {mode} fast commit on truncating inode PASS", flush=True)
