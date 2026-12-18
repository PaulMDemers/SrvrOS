"""Classic JBD transaction chains, revokes, block reuse and crash boundaries."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_ext2 import create


MAGIC = 0xc03b3998


def layout(image, block):
    with image.open("rb") as f:
        f.seek(1024+88)
        inode = int.from_bytes(f.read(2), "little")
        f.seek(max(2048, block)+8)
        table = int.from_bytes(f.read(4), "little")*block
        f.seek(table+inode+40)
        root = int.from_bytes(f.read(4), "little")
        f.seek(table+7*inode+40)
        journal = struct.unpack("<12I", f.read(48))
    return root, journal


def enable_revokes(image, block):
    _, journal = layout(image, block)
    with image.open("r+b") as f:
        f.seek(journal[0]*block+40)
        f.write(struct.pack(">I", 1))  # JBD_FEATURE_INCOMPAT_REVOKE


def check(driver, folder, block):
    disk = folder/"volume.img"
    create(folder/"tree", disk, block, kind="ext3")
    enable_revokes(disk, block)
    root, journal = layout(disk, block)
    baseline = disk.read_bytes()
    jbd = journal[0]*block
    last = struct.unpack_from(">I", baseline, jbd+16)[0]-1
    tail = int(subprocess.check_output(["debugfs", "-R", f"bmap <8> {last}", disk],
                                       stderr=subprocess.DEVNULL))
    original = baseline[root*block:(root+1)*block]
    uuid = baseline[1024+104:1024+120]

    def run(mode, at=0, status=0, op="batch", trace=False):
        env = dict(os.environ)
        if trace:
            env["SRVROS_TRACE_WRITES"] = "1"
        result = subprocess.run([driver, disk, mode, str(at), op, "ext3"], env=env,
                                stdout=subprocess.PIPE)
        assert result.returncode == status, (block, mode, at, op, result.returncode)
        if trace:
            return result.stdout
        if not status:
            return tuple(map(int, result.stdout.split()))

    def clean():
        subprocess.run(["e2fsck", "-fn", disk], capture_output=True, check=True)

    def read(path):
        return subprocess.check_output(["debugfs", "-R", "cat "+path, disk],
                                       stderr=subprocess.DEVNULL)

    def independent(raw):
        disk.write_bytes(raw)
        result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
        assert result.returncode in (0, 1), result.stderr
        clean()

    def chain(transactions, seq=17, wrap=False):
        # Independent writer. Each tuple contains directory images, revoked
        # blocks and whether the transaction has a durable commit record.
        image = bytearray(baseline)
        image[1024+96] |= 4
        struct.pack_into(">II", image, jbd+24, seq, last if wrap else 1)
        slots = iter(([tail] if wrap else []) + list(journal[1:]))

        def record(data):
            start = next(slots)*block
            image[start:start+block] = data.ljust(block, b"\0")

        for names, revoked, commit in transactions:
            for name in names:
                record(struct.pack(">IIIII", MAGIC, 1, seq, root, 8)+uuid)
                record(original.replace(b"hello", name))
            if revoked:
                record(struct.pack(">IIII", MAGIC, 5, seq, 16+4*len(revoked))+
                       b"".join(struct.pack(">I", b) for b in revoked))
            if commit:
                record(struct.pack(">III", MAGIC, 2, seq))
            seq = (seq+1) & 0xffffffff
        record(b"")
        return image

    first = ([b"first"], [], True)
    cancel = ([], [root], True)
    newer = ([b"newer"], [], True)
    for txs, expected in [
        ([first, newer], "newer"), ([first, cancel], "hello"),
        ([first, ([], [root], False)], "first"),
        ([first, ([b"newer"], [], False)], "first"),
        ([first, ([b"newer"], [root], True)], "hello"),
        ([first, cancel, newer], "newer"),
    ]:
        image = chain(txs, seq=0xffffffff, wrap=True)
        disk.write_bytes(image)
        assert run("replay-ok", op="unlink")[0] == (expected != "hello")
        clean()
        assert read("/"+expected) == b"lower"
        assert run("replay-ok", op="unlink") == (expected != "hello", 0, 0)
        with disk.open("rb") as f:
            f.seek(jbd+24)
            assert struct.unpack(">II", f.read(8)) == (sum(t[2] for t in txs)-1, 0)
        if txs[-1][2]:
            independent(image)
            assert read("/"+expected) == b"lower"

    # Two descriptors in one transaction. Revoke only the root image in
    # the next transaction and retain the nested directory update.
    nested = int(subprocess.check_output(["debugfs", "-R", "bmap /nested 0", disk],
                                         stderr=subprocess.DEVNULL))
    multi = chain([([b"first", b"other"], [], True), cancel])
    struct.pack_into(">I", multi, journal[3]*block+12, nested)
    contents = baseline[nested*block:(nested+1)*block]
    assert contents.count(b"empty") == 1
    multi[journal[4]*block:(journal[4]+1)*block] = contents.replace(b"empty", b"moved")
    disk.write_bytes(multi)
    assert run("replay-ok", op="unlink")[0] == 0
    clean()
    recovered = disk.read_bytes()
    assert recovered[nested*block:(nested+1)*block] == contents.replace(b"empty", b"moved")
    independent(multi)
    assert disk.read_bytes()[nested*block:(nested+1)*block] == recovered[nested*block:(nested+1)*block]

    image = chain([first, cancel])
    revoke = journal[4]*block
    for offset, value in [(jbd+40, 0), (revoke+12, 12), (revoke+12, 19),
                          (revoke+12, block+4), (revoke+16, 0xffffffff),
                          (revoke+8, 19), (journal[5]*block+8, 20)]:
        bad = bytearray(image)
        struct.pack_into(">I", bad, offset, value)
        disk.write_bytes(bad)
        run("reject")
        assert disk.read_bytes() == bad
    print(f"ext3 {block} sequence and ring wrap, committed and incomplete revokes PASS", flush=True)

    for op in ("moves", "exercise"):
        disk.write_bytes(baseline)
        run(op, op=op)
        clean()

    disk.write_bytes(baseline)
    trace = run("normal", trace=True)
    clean()
    assert read("/reused") == b"replacement payload" and read("/data") == b"lower"
    writes, flushes = map(int, trace.splitlines()[-1].split())
    touched = {int(n)//block*block for n in re.findall(rb"offset=(\d+)", trace)}
    commits = [trace.split(f"flush-trace: call={i}\n".encode())[0].count(b"write-trace:")
               for i in range(4, 20, 3)]
    assert flushes == 22 and len(set(commits)) == 6

    def restore(snapshot):
        with disk.open("r+b") as f:
            for pos in touched:
                f.seek(pos)
                f.write(snapshot[pos:pos+block])

    restore(baseline)
    run("flush-cut", 19, 78)
    pending = disk.read_bytes()
    assert run("read") == (2, 0, 0) and disk.read_bytes() == pending
    assert struct.pack(">II", MAGIC, 5) in pending
    after, nw, nf = run("replay-ok")
    assert after == 6 and nw and nf
    clean()
    independent(pending)
    assert read("/reused") == b"replacement payload" and read("/data") == b"lower"
    reused = int(subprocess.check_output(["debugfs", "-R", "bmap /reused 0", disk],
                                         stderr=subprocess.DEVNULL))
    start = pending.index(struct.pack(">II", MAGIC, 5))
    assert struct.unpack_from(">II", pending, start+12) == (20, reused)
    disk.write_bytes(baseline)

    cases = 0
    for replay, snapshot, wc, fc in [(False, baseline, writes, flushes), (True, pending, nw, nf)]:
        for mode, count, status in [("write", wc, 0), ("cut", wc, 77), ("tear", wc, 79),
                                    ("flush", fc, 0), ("flush-cut", fc, 78)]:
            for at in range(1, count+1):
                restore(snapshot)
                run(("replay-" if replay else "")+mode, at, status)
                if replay:
                    steps = 6
                elif mode.startswith("flush"):
                    steps = sum(at >= i for i in range(4, 20, 3))
                else:
                    steps = sum(at-(mode == "write") >= n for n in commits)
                visible = [0, 1, 2, 1, 0, 5, 6][steps]
                assert run("replay-ok")[0] == visible, (mode, at, steps)
                clean()
                assert run("replay-ok") == (visible, 0, 0)
                cases += 1
    print(f"ext3 {block} {cases} batch and recovery interruption cases PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory(prefix="srvros-jbd-") as tmp:
            check(args.driver, Path(tmp), size)
