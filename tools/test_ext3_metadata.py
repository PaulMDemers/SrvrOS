"""Ext3 atomic metadata updates spanning many block groups and descriptors."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_ext3_data import configure


def volume(tree, disk, block, version, tiny=False):
    # Replacing /data retires blocks in dozens of groups in one rename.
    tree.mkdir()
    (tree/"hello").write_bytes(b"lower")
    (tree/"Hello").write_bytes(b"hello")
    size = 60 if tiny else {1024: 17, 2048: 24, 4096: 46}[block]
    with (tree/"data").open("wb") as f:
        for _ in range(size):
            f.write(b"x"*(1 << 20))
        if tiny:
            f.write(b"x"*(256 << 10))
    extra = ["-i", "1024", "-I", "512", "-J", "size=1"] if tiny else []
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext3", "-b", str(block), "-g", "256",
                    "-O", "^resize_inode", *extra, "-d", tree, disk,
                    "144M" if tiny else f"{size+31}M"], check=True)
    return configure(disk, block, version, revoke=True)


def clean(disk):
    subprocess.run(["e2fsck", "-fn", disk], capture_output=True, check=True)


def check(driver, folder, block, version):
    disk = folder/"volume.img"
    journal = volume(folder/"tree", disk, block, version)
    baseline = disk.read_bytes()

    def run(mode, at=0, status=0, trace=False):
        env = dict(os.environ)
        if trace:
            env["SRVROS_TRACE_WRITES"] = "1"
        result = subprocess.run([driver, disk, mode, str(at), "replace", "ext3"],
                                env=env, stdout=subprocess.PIPE)
        assert result.returncode == status, (block, version, mode, at, result.returncode)
        if trace:
            return result.stdout
        if not status:
            return tuple(map(int, result.stdout.split()))

    trace = run("normal", trace=True)
    writes, flushes = map(int, trace.splitlines()[-1].split())
    offsets = [int(n) for n in re.findall(rb"offset=(\d+)", trace)]
    touched = {n//block*block for n in offsets}
    commit_at = trace.split(b"flush-trace: call=4\n")[0].count(b"write-trace:")
    clean(disk)
    assert run("read") == (1, 0, 0)
    disk.write_bytes(baseline)
    run("flush-cut", 4, 78)
    pending = disk.read_bytes()
    assert run("read") == (2, 0, 0)
    after, rw, rf = run("replay-ok")
    images = rw-2  # Recovery also retires the tail and clears RECOVER.
    assert after and images > 80 and rf == 3
    clean(disk)
    assert run("replay-ok") == (1, 0, 0)

    # Count actual descriptor headers among the blocks written before commit.
    headers = [p for p in offsets[:commit_at] if pending[p:p+8] == bytes.fromhex("c03b399800000001")]
    assert len(headers) >= (3 if block == 1024 and version == 3 else 2 if block == 1024 else 1)
    assert journal[1]*block in headers
    disk.write_bytes(pending)
    result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
    assert result.returncode in (0, 1), result.stderr
    clean(disk)
    assert run("read") == (1, 0, 0)
    if version:
        for offset in (headers[0]+block-1, offsets[85]+7):
            damaged = bytearray(pending)
            damaged[offset] ^= 1
            disk.write_bytes(damaged)
            run("reject")
            assert disk.read_bytes() == damaged
    print(f"ext3 {block} v{version} {images} images, {len(headers)} descriptors, independent replay PASS",
          flush=True)

    if block != 1024 or version != 3:
        return
    # Inject an allocation failure while growing the transaction past 80 images.
    disk.write_bytes(baseline)
    assert run("capacity", 100) == (0, 0)
    assert disk.read_bytes() == baseline

    # Append to an earlier committed transaction with a shared superblock.
    result = subprocess.run([driver, disk, "flush-cut", "7", "metadata-chain", "ext3"])
    assert result.returncode == 78
    assert run("replay-ok")[0] == 1
    assert subprocess.check_output(["debugfs", "-R", "cat /other", disk],
                                   stderr=subprocess.DEVNULL) == b"replacement payload"
    clean(disk)
    print("ext3 metadata allocation failure and outstanding transaction PASS", flush=True)

    cases = 0
    for replay, snapshot, wc, fc in [(False, baseline, writes, flushes), (True, pending, rw, rf)]:
        disk.write_bytes(snapshot)
        for mode, count, status in [("write", wc, 0), ("tear", wc, 79), ("cut", wc, 77),
                                    ("flush", fc, 0), ("flush-cut", fc, 78)]:
            for at in range(1, count+1):
                with disk.open("r+b") as f:
                    for pos in touched:
                        f.seek(pos)
                        f.write(snapshot[pos:pos+block])
                run(("replay-" if replay else "")+mode, at, status)
                expected = replay or (at >= 4 if mode.startswith("flush")
                                      else at-(mode == "write") >= commit_at)
                assert run("replay-ok")[0] == expected, (mode, at, replay)
                assert run("replay-ok") == (expected, 0, 0)
                clean(disk)
                cases += 1
    print(f"ext3 metadata {cases} interruption and replay cases PASS", flush=True)

    # Exercise metadata publication after a series of full-data checkpoints.
    disk.write_bytes(baseline)
    args = ["0", "large-create", "ext3", str(13 << 20)]
    subprocess.run([driver, disk, "normal", *args], check=True, capture_output=True)
    assert subprocess.check_output([driver, disk, "read", *args]).split() == [b"1", b"0", b"0"]
    clean(disk)
    print("ext3 multi-group full data publication PASS", flush=True)


def capacity(driver, folder):
    disk = folder/"small.img"
    # The same images fit with compact v1 tags but exceed the 1 MiB
    # journal with v3 descriptors. Exercise space accounting before I/O.
    journal = volume(folder/"tree", disk, 1024, 1, tiny=True)
    with disk.open("rb") as f:
        f.seek(journal[0]*1024)
        compact = f.read(1024)
    configure(disk, 1024, 3, revoke=True)
    before = hashlib.sha256(disk.read_bytes()).digest()
    result = subprocess.check_output([driver, disk, "capacity", "0", "replace", "ext3"])
    assert result.split() == [b"0", b"0"]
    assert hashlib.sha256(disk.read_bytes()).digest() == before
    clean(disk)
    with disk.open("r+b") as f:
        f.seek(journal[0]*1024)
        f.write(compact)
    cut = subprocess.run([driver, disk, "flush-cut", "4", "replace", "ext3"])
    assert cut.returncode == 78
    result = subprocess.check_output([driver, disk, "replay-ok", "0", "replace", "ext3"])
    state, writes, flushes = map(int, result.split())
    assert state and 1000 < writes-2 < 1024 and flushes == 3
    clean(disk)
    print(f"ext3 capacity v3 refusal without writes, v1 replay of {writes-2} images PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (4096, 2048, 1024):
        for checksum in range(4):
            with tempfile.TemporaryDirectory(prefix="srvros-ext3-metadata-") as tmp:
                check(args.driver, Path(tmp), size, checksum)
    with tempfile.TemporaryDirectory(prefix="srvros-ext3-capacity-") as tmp:
        capacity(args.driver, Path(tmp))
