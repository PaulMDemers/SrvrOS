"""Full-data ext3 writes spanning multiple journal checkpoints."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext3_data import configure, crc32c


def pattern(length, start=0):
    chunk = bytes.fromhex("c03b3998")+bytes((i*17+3) & 255 for i in range(4, 1024))
    blocks, tail = divmod(length, 1024)
    data = bytearray(chunk*blocks + (chunk[:tail] if tail >= 4 else bytes([3, 20, 37])[:tail]))
    for i in range(0, length-7, 1024):
        struct.pack_into("<H", data, i+4, (start+i)//1024)
    return data


def check(driver, folder, block, version):
    disk = folder/"volume.img"
    create(folder/"tree", disk, block, kind="ext3")
    hard = version in (1, 3)
    if hard:
        subprocess.run(["debugfs", "-w", "-R", "set_inode_field /Hello flags 0x4000", disk],
                       check=True, capture_output=True)
    journal = configure(disk, block, version, revoke=version >= 2, full=not hard)
    baseline = disk.read_bytes()
    desc = journal[1]*block
    path = "/Hello" if hard else "/large"
    length = 64*block+1
    op = "large-hard" if hard else "large-create"

    def run(mode, at=0, code=0, trace=False):
        env = dict(os.environ)
        if trace:
            env["SRVROS_TRACE_WRITES"] = "1"
        p = subprocess.run([driver, disk, mode, str(at), op, "ext3", str(length)],
                           env=env, stdout=subprocess.PIPE)
        assert p.returncode == code, (block, version, mode, at, p.returncode)
        if trace:
            return p.stdout
        if not code:
            return tuple(map(int, p.stdout.split()))

    def verify(after):
        subprocess.run(["e2fsck", "-fn", disk], check=True, capture_output=True)
        expected = pattern(length) if after else b"hello" if hard else b""
        for name in ([path, "/nested/link"] if hard else [path]):
            actual = subprocess.check_output(["debugfs", "-R", "cat "+name, disk],
                                             stderr=subprocess.DEVNULL)
            assert actual == expected, (name, len(actual), len(expected))

    trace = run("normal", trace=True)
    verify(True)
    writes, flushes = map(int, trace.splitlines()[-1].split())
    assert flushes == 21
    touched = {int(n)//block*block for n in re.findall(rb"offset=(\d+)", trace)}
    commit_at = trace.split(b"flush-trace: call=18\n")[0].count(b"write-trace:")
    tests = [(baseline, writes, flushes, None)]
    for barrier in (4, 11, 18):
        disk.write_bytes(baseline)
        run("flush-cut", barrier, 78)
        pending = disk.read_bytes()
        after = barrier == 18
        if not after:
            # Escaped contents remain in the log until the checkpoint.
            home = struct.unpack_from(">I", pending, desc+12)[0]*block
            assert pending[home:home+block] == baseline[home:home+block]
            image = journal[2]*block
            assert pending[image:image+block] == bytes(4)+pattern(block, 0 if barrier == 4 else 60*block)[4:]
        assert run("read") == (2, 0, 0)
        state, rw, rf = run("replay-ok")
        assert state == after and rw and rf
        verify(after)
        assert run("replay-ok") == (after, 0, 0)
        tests.append((pending, rw, rf, after))
        disk.write_bytes(pending)
        result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
        assert result.returncode in (0, 1), result.stderr
        verify(after)
        if barrier == 4 and not version:
            # Even a valid marker must never authorize an allocated target.
            live = int(subprocess.check_output(["debugfs", "-R", "bmap /Hello 0", disk],
                                               stderr=subprocess.DEVNULL))
            damaged = bytearray(pending)
            struct.pack_into(">I", damaged, desc+12, live)
            uuid = damaged[1024+104:1024+120]
            struct.pack_into(">I", damaged, desc+block-4, crc32c(uuid+damaged[desc:desc+block-4]))
            disk.write_bytes(damaged)
            run("reject")
            assert disk.read_bytes() == damaged
            damaged = bytearray(pending)
            damaged[desc+block-1] ^= 1
            disk.write_bytes(damaged)
            run("reject")
            assert disk.read_bytes() == damaged

    cases = 0
    if block == 1024 and version == 3:
        for snapshot, wc, fc, final in tests:
            disk.write_bytes(snapshot)
            for mode, count, status in [("write", wc, 0), ("cut", wc, 77), ("tear", wc, 79),
                                        ("flush", fc, 0), ("flush-cut", fc, 78)]:
                for at in range(1, count+1):
                    with disk.open("r+b") as f:
                        for pos in touched:
                            f.seek(pos)
                            f.write(snapshot[pos:pos+block])
                    run(("replay-" if final is not None else "")+mode, at, status)
                    expected = final if final is not None else (
                        at >= 18 if mode.startswith("flush") else at-(mode == "write") >= commit_at)
                    assert run("replay-ok")[0] == expected, (mode, at, final)
                    verify(expected)
                    assert run("replay-ok") == (expected, 0, 0)
                    cases += 1
        print(f"ext3 large writes {cases} interruption and replay cases PASS", flush=True)

    # Exact staging boundary (119 data blocks plus one pointer), double
    # indirection, and a file larger than the entire journal.
    for length in (119*block, (13+block//4)*block, 5*1024*1024+37):
        disk.write_bytes(baseline)
        run("normal")
        assert run("read") == (1, 0, 0)
        verify(True)
    print(f"ext3 large {block} checksum v{version} {op}, checkpoint and e2fsck PASS", flush=True)


def maximum(driver, folder):
    # Replace a 32 MiB file with the full 64 MiB, draining an unrelated
    # outstanding commit on a revoke-enabled journal before the first batch.
    disk = folder/"maximum.img"
    tree = folder/"tree"
    tree.mkdir()
    (tree/"Hello").write_bytes(b"hello")
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext3", "-b", "1024",
                    "-d", tree, disk, "128M"], check=True)
    configure(disk, 1024, 3, revoke=True)
    for mode in ("normal", "read"):
        result = subprocess.check_output([driver, disk, mode, "0", "large-chain", "ext3", str(64<<20)])
        if mode == "read":
            assert result.split() == [b"1", b"0", b"0"]
    subprocess.run(["e2fsck", "-fn", disk], check=True, capture_output=True)
    assert subprocess.check_output(["debugfs", "-R", "cat /hello", disk],
                                   stderr=subprocess.DEVNULL) == b"replacement payload"
    print("ext3 large replacement, outstanding commit and 64 MiB remount PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="srvros-ext3-limit-") as tmp:
        maximum(args.driver, Path(tmp))
    for size in (1024, 2048, 4096):
        for checksum in range(4):
            with tempfile.TemporaryDirectory(prefix="srvros-ext3-large-") as tmp:
                check(args.driver, Path(tmp), size, checksum)
