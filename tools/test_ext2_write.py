"""Write disposable ext2, ext3 and ext4 volumes, then check them with independent readers."""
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


def check(driver, folder, block, legacy, kind):
    journaled = kind in ("ext3", "ext4")
    ext4 = kind == "ext4"
    image = folder/"disk.img"
    create(folder/"tree", image, block, legacy, kind)
    # At larger block sizes the superblock shares a block with boot bytes.
    # Force a JBD escape and verify replay preserves those bytes exactly.
    magic = bytes.fromhex("c03b3998")
    if journaled and block > 1024:
        with image.open("r+b") as disk:
            disk.write(magic)
    baseline = image.read_bytes()

    def attempt(mode, at=0, status=0, op="overwrite"):
        result = subprocess.run([driver, image, mode, str(at), op, kind], stdout=subprocess.PIPE)
        assert result.returncode == status, (op, mode, at, result.returncode)
        if not status:
            return tuple(map(int, result.stdout.split()))

    def read(path):
        return subprocess.check_output(["debugfs", "-R", f'cat "{path}"', image], stderr=subprocess.DEVNULL)

    def clean():
        if journaled and block > 1024:
            with image.open("rb") as disk:
                assert disk.read(4) == magic
        subprocess.run(["e2fsck", "-fn", image], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    attempt("permissions")
    clean()
    record = subprocess.check_output(["debugfs", "-R", "stat /Hello", image], stderr=subprocess.DEVNULL)
    assert b"70000" in record and b"80000" in record and b"0640" in record
    print(f"{kind} {block} stream leases and hard-linked metadata persistence PASS", flush=True)
    image.write_bytes(baseline)
    attempt("moves")
    clean()
    assert read("/archive/tree/Long name.txt") == b"nested"
    assert read("/archive/tree/link") == read("/data") == b"replacement payload"
    assert read("/Hello") == b"lower"
    print(f"{kind} {block} directory moves, replacement, hard links and remount PASS", flush=True)
    image.write_bytes(baseline)
    attempt("exercise")
    clean()
    pattern = bytes((i*19+5) & 255 for i in range(256))
    assert read("/folder/moved file") == pattern*20480+pattern[:37]
    for path in ("/data", "/nested/link", "/nested/empty"):
        assert read(path) == b"replacement payload"
    assert read("/hello") == b"lower"
    print(f"{kind} {block} revision {int(not legacy)} writes, remount, debugfs and e2fsck PASS", flush=True)
    if legacy:
        image.write_bytes(baseline)
        attempt("flush-cut", 2, 78, "tree")
        assert attempt("replay-ok", op="tree")[0]
        clean()
        return
    desc = max(2048, block)
    table = struct.unpack_from("<I", baseline, desc+8)[0]*block
    inode = struct.unpack_from("<H", baseline, 1024+88)[0]
    root = struct.unpack_from("<I", baseline, table+inode+(60 if ext4 else 40))[0]*block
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
        attempt("reject" if ext4 else mode)
        assert image.read_bytes() == damaged
    if not journaled and block == 1024:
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
    if ext4:
        from test_ext4_journal import interoperability
        interoperability(driver, folder, image, block, baseline, root, table, inode)
        from test_ext4_trees import trees
        trees(driver, folder, image, block, baseline)
        from test_ext4_links import writable_links
        writable_links(driver, folder, block)
    if kind == "ext3":
        # e2fsprogs -> SrvrOS. Change one directory entry without changing
        # record lengths, ownership or any other metadata.
        home = baseline[root:root+block]
        assert home.count(b"hello") == 1
        (folder/"directory").write_bytes(home.replace(b"hello", b"other"))
        image.write_bytes(baseline)
        commands = f"journal_open\njournal_write -b {root//block} directory\njournal_close\n"
        subprocess.run(["debugfs", "-w", image.resolve()], input=commands.encode(),
                       cwd=folder, check=True, stdout=subprocess.DEVNULL)
        assert attempt("read", op="unlink") == (2, 0, 0)
        foreign = image.read_bytes()
        assert attempt("replay-ok", op="unlink")[0] == 1
        assert read("/other") == b"lower"
        clean()
        print(f"ext3 {block} replay of debugfs transaction PASS", flush=True)

        jbd, descriptor, contents, commit, following = (
            b*block for b in struct.unpack_from("<5I", foreign, table+7*inode+40))
        last = struct.unpack_from(">I", foreign, jbd+16)[0]-1
        tail = int(subprocess.check_output(["debugfs", "-R", f"bmap <8> {last}", image],
                                           stderr=subprocess.DEVNULL))*block
        wrapped = bytearray(foreign)
        for src, dst in [(descriptor, tail), (contents, descriptor), (commit, contents)]:
            wrapped[dst:dst+block] = foreign[src:src+block]
        wrapped[commit:commit+block] = bytes(block)
        struct.pack_into(">I", wrapped, jbd+28, last)
        image.write_bytes(wrapped)
        assert attempt("replay-ok", op="unlink")[0] == 1
        assert read("/other") == b"lower"
        clean()

        # A valid directory record redirected to file data or the log itself
        # must never reach disk. Also refuse a malformed following descriptor.
        target = struct.unpack_from("<I", baseline, table+(ino-1)*inode+40)[0]
        seq = struct.unpack_from(">I", foreign, jbd+24)[0]
        for offset, patch in [
            (descriptor+12, struct.pack(">I", target)),
            (descriptor+12, struct.pack(">I", jbd//block)),
            (commit+8, struct.pack(">I", seq+1)),
            (following, struct.pack(">III", 0xc03b3998, 1, seq+1)),
            (contents+4, bytes(2)),
        ]:
            damaged = bytearray(foreign)
            damaged[offset:offset+len(patch)] = patch
            image.write_bytes(damaged)
            attempt("reject")
            assert image.read_bytes() == damaged
        print(f"ext3 {block} wraparound and unsafe journal refusal PASS", flush=True)

    operations = ["overwrite", "replace", "tree", "dir-replace"]
    if block == 1024:
        operations.extend(["create", "mkdir", "move", "unlink"])
    for op in operations:
        image.write_bytes(baseline)
        trace = subprocess.check_output([driver, image, "normal", "0", op, kind],
                                        env={**os.environ, "SRVROS_TRACE_WRITES": "1"})
        writes, flushes = map(int, trace.splitlines()[-1].split())
        commit_flush = 4 if journaled else 2
        commit = trace.split(f"flush-trace: call={commit_flush-1}".encode())[0].count(b"write-trace:")+1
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
                        after = replay or at >= commit_flush
                    else:
                        after = at > commit or (at == commit and mode != "write")
                    visible = after
                    if journaled:
                        with image.open("rb") as disk:
                            disk.seek(1024+96)
                            dirty = disk.read(1)[0] & 4
                            if ext4 and not dirty:
                                from test_ext4 import crc32c
                                disk.seek(1024)
                                sb = disk.read(1024)
                                dirty = crc32c(sb[:1020]) != int.from_bytes(sb[1020:], "little")
                            if dirty:
                                visible = 2  # refuse read-only when recovery is required
                    assert attempt("read", op=op) == (visible, 0, 0), (mode, at, op)
                    assert attempt("replay-ok", op=op)[0] == after
                    clean()
                    assert attempt("replay-ok", op=op) == (after, 0, 0)
            return sum(n for _, n, _ in faults)

        cases = matrix(baseline, writes, flushes, False)
        restore(baseline)
        attempt("flush-cut", commit_flush, 78, op)
        pending = image.read_bytes()
        for mode in ("read", "pending-usb"):
            assert attempt(mode, op=op) == (2 if journaled else 1, 0, 0) and image.read_bytes() == pending
        after, nw, nf = attempt("replay-ok", op=op)
        assert after and nw and nf
        cases += matrix(pending, nw, nf, True)
        if journaled and op == "replace":
            # SrvrOS -> e2fsprogs. Only replay the log, no general repair.
            image.write_bytes(pending)
            result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", image],
                                    stdout=subprocess.DEVNULL)
            assert result.returncode in (0, 1)
            assert read("/data") == b"lower"
            clean()
            print(f"{kind} {block} independent journal replay PASS", flush=True)
        if kind == "ext3" and op == "tree":
            journal = table+7*inode
            jbd, descriptor = struct.unpack_from("<II", pending, journal+40)
            for offset in (jbd*block+24, descriptor*block, descriptor*block+16,
                           descriptor*block+20, descriptor*block+8):
                damaged = bytearray(pending)
                damaged[offset] ^= 128
                image.write_bytes(damaged)
                attempt("reject")
                assert image.read_bytes() == damaged
        if not journaled and op == "tree":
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
        print(f"{kind} {block} {op} {cases} interruption and replay cases PASS", flush=True)


def large_tree(driver, folder):
    root = folder / "tree"
    for i in range(17):
        package = root / f"p{i}"
        package.mkdir(parents=True)
        for j in range(256):
            (package / f"f{j}").touch()
    image = folder / "large.ext2"
    subprocess.run(["mke2fs", "-q", "-t", "ext2", "-F", "-b", "4096", "-g", "4096",
                    "-N", "8192", "-d", root, image, "64M"], check=True)
    subprocess.run([driver, image, "normal", "0", "packages"], check=True)
    subprocess.run(["e2fsck", "-fn", image], check=True)
    print("ext2 large tree create, link, remount and unlink PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    parser.add_argument("--ext3", action="store_true")
    parser.add_argument("--ext4", action="store_true")
    args = parser.parse_args()
    kind = "ext4" if args.ext4 else "ext3" if args.ext3 else "ext2"
    if kind == "ext2":
        with tempfile.TemporaryDirectory(prefix="srvros-ext2-large-") as tmp:
            large_tree(args.driver, Path(tmp))
    for size, legacy in ((1024, False), (2048, False), (4096, False), (1024, True)):
        if legacy and kind != "ext2":
            continue
        with tempfile.TemporaryDirectory(prefix=f"srvros-{kind}-write-") as tmp:
            check(args.driver, Path(tmp), size, legacy, kind)
