"""Write disposable ext2 volumes, then check them with independent readers."""
import argparse
import os
import re
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from test_ext2 import create


def forge_payload(pending, block, marker, index, target):
    """Append a checksummed entry trying to replay into an ordinary file."""
    data = bytearray(pending)
    count = struct.unpack_from("<I", data, marker+16)[0]
    last = struct.unpack_from("<I", data, index+12*count-4)[0]
    struct.pack_into("<III", data, index+12*count, target, last-1, last-2)
    for b in (last-1, last-2):
        data[b*block:(b+1)*block] = pending[target*block:(target+1)*block]
    data[(last-2)*block] ^= 1
    struct.pack_into("<I", data, marker+16, count+1)
    identity = struct.unpack_from("<I", data, marker+8)[0]
    crc = zlib.crc32(data[index:index+block], identity ^ 0xffffffff)
    for i in range(count+1):
        for b in struct.unpack_from("<II", data, index+12*i+4):
            crc = zlib.crc32(data[b*block:(b+1)*block], crc)
    struct.pack_into("<I", data, marker+24, crc ^ 0xffffffff)
    struct.pack_into("<I", data, marker+28, zlib.crc32(data[marker:marker+28]) ^ 0xffffffff)
    data[marker+block//2:marker+block//2+32] = data[marker:marker+32]
    return data


def check(driver, folder, block, legacy):
    image = folder/"disk.img"
    create(folder/"tree", image, block, legacy)
    baseline = image.read_bytes()

    def attempt(mode, at=0, status=0, op="overwrite"):
        result = subprocess.run([driver, image, mode, str(at), op], stdout=subprocess.PIPE)
        assert result.returncode == status, (op, mode, at, result.returncode)
        if not status:
            return tuple(map(int, result.stdout.split()))

    def read(path):
        return subprocess.check_output(["debugfs", "-R", f'cat "{path}"', image], stderr=subprocess.DEVNULL)

    def clean():
        subprocess.run(["e2fsck", "-fn", image], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    attempt("moves")
    clean()
    assert read("/archive/tree/Long name.txt") == b"nested"
    assert read("/archive/tree/link") == read("/data") == b"replacement payload"
    assert read("/Hello") == b"lower"
    print(f"ext2 {block} directory moves, replacement, hard links and remount PASS", flush=True)
    image.write_bytes(baseline)
    attempt("exercise")
    clean()
    pattern = bytes((i*19+5) & 255 for i in range(256))
    assert read("/folder/moved file") == pattern*20480+pattern[:37]
    for path in ("/data", "/nested/link", "/nested/empty"):
        assert read(path) == b"replacement payload"
    assert read("/hello") == b"lower"
    print(f"ext2 {block} revision {int(not legacy)} writes, remount, debugfs and e2fsck PASS", flush=True)
    if legacy:
        image.write_bytes(baseline)
        attempt("flush-cut", 2, 78, "tree")
        assert attempt("replay-ok", op="tree")[0]
        clean()
        return
    desc = max(2048, block)
    table = struct.unpack_from("<I", baseline, desc+8)[0]*block
    inode = struct.unpack_from("<H", baseline, 1024+88)[0]
    root = struct.unpack_from("<I", baseline, table+inode+40)[0]*block
    pos = root
    while pos < root+block:
        ino, span, length = struct.unpack_from("<IHB", baseline, pos)
        if baseline[pos+8:pos+8+length] == b"data":
            break
        pos += span
    assert pos < root+block
    for offset, mask, mode in [(desc+14, 1, "reject"), (desc+16, 1, "reject"),
                               (1024+16, 1, "reject"), (1024+58, 1, "reject"),
                               (table+(ino-1)*inode+32, 16, "protected"),
                               (table+(ino-1)*inode+32, 32, "protected")]:
        damaged = bytearray(baseline)
        damaged[offset] ^= mask
        image.write_bytes(damaged)
        attempt(mode)
        assert image.read_bytes() == damaged
    if block == 1024:
        # Leave only two free blocks, accounting for the indirect map.
        free = struct.unpack_from("<I", baseline, 1024+12)[0]
        n = free-2
        while n+2+(n-268+255)//256 > free-2:
            n -= 1
        filler = folder/"filler"
        filler.write_bytes(b"x"*(n*block))
        image.write_bytes(baseline)
        subprocess.run(["debugfs", "-w", "-R", 'write "filler" /filler', image.resolve()],
                       cwd=folder, check=True, stdout=subprocess.DEVNULL)
        clean()
        full = image.read_bytes()
        assert struct.unpack_from("<I", full, 1024+12)[0] <= 3
        attempt("full")
        assert image.read_bytes() == full
        print("ext2 insufficient log space refuses rename without writes PASS", flush=True)
    operations = ["overwrite", "replace", "tree", "dir-replace"]
    if block == 1024:
        operations.extend(["create", "mkdir", "move", "unlink"])
    for op in operations:
        image.write_bytes(baseline)
        trace = subprocess.check_output([driver, image, "normal", "0", op],
                                        env={**os.environ, "SRVROS_TRACE_WRITES": "1"})
        writes, flushes = map(int, trace.splitlines()[-1].split())
        commit = trace.split(b"flush-trace: call=1")[0].count(b"write-trace:")+1
        touched = {int(pos)//block*block for pos in re.findall(rb"offset=(\d+)", trace)}
        clean()

        def restore(snapshot):
            # Restore only the blocks touched by this deterministic operation.
            with image.open("r+b") as disk:
                for pos in touched:
                    disk.seek(pos)
                    disk.write(snapshot[pos:pos+block])

        def matrix(snapshot, nw, nf, replay):
            faults = [("write", nw, 0), ("cut", nw, 77), ("tear", nw, 79),
                      ("flush", nf, 0), ("flush-cut", nf, 78)]
            for mode, count, status in faults:
                for at in range(1, count+1):
                    restore(snapshot)
                    attempt(("replay-" if replay else "")+mode, at, status, op)
                    if replay or mode.startswith("flush"):
                        after = replay or at >= 2
                    else:
                        after = at > commit or (at == commit and mode != "write")
                    assert attempt("read", op=op) == (after, 0, 0), (mode, at, op)
                    assert attempt("replay-ok", op=op)[0] == after
                    clean()
                    assert attempt("replay-ok", op=op) == (after, 0, 0)
            return sum(n for _, n, _ in faults)

        cases = matrix(baseline, writes, flushes, False)
        restore(baseline)
        attempt("flush-cut", 2, 78, op)
        pending = image.read_bytes()
        assert attempt("read", op=op) == (1, 0, 0) and image.read_bytes() == pending
        after, nw, nf = attempt("replay-ok", op=op)
        assert after and nw and nf
        cases += matrix(pending, nw, nf, True)
        if op == "tree":
            marker = pending.index(b"SRVRE201")
            index = struct.unpack_from("<I", pending, marker+20)[0]*block
            prior, redo = struct.unpack_from("<II", pending, index+4)
            for offset in (marker+24, marker+block//2, index, prior*block, redo*block, 1024+12):
                damaged = bytearray(pending)
                damaged[offset] ^= 128
                image.write_bytes(damaged)
                attempt("reject")
                assert image.read_bytes() == damaged
            target = struct.unpack_from("<I", baseline, table+(ino-1)*inode+40)[0]
            forged = forge_payload(pending, block, marker, index, target)
            image.write_bytes(forged)
            attempt("reject")
            assert image.read_bytes() == forged
        print(f"ext2 {block} {op} {cases} interruption and replay cases PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size, legacy in ((1024, False), (2048, False), (4096, False), (1024, True)):
        with tempfile.TemporaryDirectory(prefix="srvros-ext2-write-") as tmp:
            check(args.driver, Path(tmp), size, legacy)
