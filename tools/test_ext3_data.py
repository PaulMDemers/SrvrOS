"""Journal checksums, escaped file contents and independent ext3 recovery."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext3_revokes import layout


def crc32c(data):
    value = 0xffffffff
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0x82f63b78 if value & 1 else 0)
    return value


def configure(disk, block, version, revoke=False, full=True):
    if full:
        subprocess.run(["tune2fs", "-o", "journal_data", disk], check=True, capture_output=True)
    _, journal = layout(disk, block)
    with disk.open("r+b") as f:
        f.seek(journal[0]*block)
        header = bytearray(f.read(1024))
        struct.pack_into(">II", header, 36, int(version == 1), [0, 0, 8, 16][version] | revoke)
        if version >= 2:
            header[80] = 4
            header[252:256] = bytes(4)
            struct.pack_into(">I", header, 252, crc32c(header))
        f.seek(journal[0]*block)
        f.write(header)
    return journal


def check(driver, folder, block, version):
    disk = folder/"volume.img"
    create(folder/"tree", disk, block, kind="ext3")
    journal = configure(disk, block, version)
    baseline = disk.read_bytes()
    jbd, desc = (b*block for b in journal[:2])

    def run(mode, at=0, code=0, op="overwrite", trace=False):
        env = dict(os.environ)
        if trace:
            env["SRVROS_TRACE_WRITES"] = "1"
        p = subprocess.run([driver, disk, mode, str(at), op, "ext3"], env=env, stdout=subprocess.PIPE)
        assert p.returncode == code, (block, version, mode, at, op, p.returncode)
        if trace:
            return p.stdout
        if not code:
            return tuple(map(int, p.stdout.split()))

    def clean():
        subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    def read(path):
        return subprocess.check_output(["debugfs", "-R", "cat "+path, disk], stderr=subprocess.DEVNULL)

    def independent(image, path, expected):
        disk.write_bytes(image)
        p = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
        assert p.returncode in (0, 1), p.stderr
        assert read(path) == expected, (version, block, path, p.stdout, p.stderr)
        clean()

    def reject(image, offset):
        damaged = bytearray(image)
        damaged[offset] ^= 0x80
        disk.write_bytes(damaged)
        run("reject")
        assert disk.read_bytes() == damaged

    clean()
    trace = run("normal", trace=True)
    clean()
    disk.write_bytes(baseline)
    run("flush-cut", 4, 78)
    pending = disk.read_bytes()
    assert read("/hello") == b"lower"
    payload = b"replacement payload"
    data = pending.index(payload)
    assert data in [b*block for b in journal[2:]]
    commit = pending.index(bytes.fromhex("c03b399800000002"), desc)
    assert run("read") == (2, 0, 0)
    after, rw, rf = run("replay-ok")
    assert after and rw and rf
    clean()
    assert read("/hello") == payload
    independent(pending, "/hello", payload)
    if version:
        for offset in (data+1, desc+block-1, commit+16):
            reject(pending, offset)
    if version >= 2:
        reject(baseline, jbd+252)
        reject(pending, jbd+24)
        # A damaged feature bit must not downgrade the journal to unchecked.
        damaged = bytearray(pending)
        damaged[jbd+43] = 0
        disk.write_bytes(damaged)
        run("reject")
        assert disk.read_bytes() == damaged
    print(f"ext3 {block} checksum v{version} data commit, replay and e2fsck PASS", flush=True)

    # A 64-block file needs indirect mapping and two v3 descriptors at 1 KiB.
    disk.write_bytes(baseline)
    run("flush-cut", 4, 78, "full-data")
    large = disk.read_bytes()
    data = bytearray((i*17+3) & 255 for i in range(64*block))
    data[:4] = bytes.fromhex("c03b3998")
    assert bytes(data[:block]) not in large
    assert run("replay-ok")[0] == 0
    assert read("/large") == data
    clean()
    independent(large, "/large", data)

    # Only the tagged inode should journal its payload in ordered mode.
    disk.write_bytes(baseline)
    subprocess.run(["tune2fs", "-o", "journal_data_ordered", disk], check=True, capture_output=True)
    ordered = disk.read_bytes()
    run("flush-cut", 4, 78)
    early = disk.read_bytes()
    assert early.index(payload) not in [b*block for b in journal]
    assert run("replay-ok")[0]
    clean()
    disk.write_bytes(ordered)
    subprocess.run(["debugfs", "-w", "-R", "set_inode_field /hello flags 0x4000", disk],
                   check=True, capture_output=True)
    run("flush-cut", 4, 78)
    flagged = disk.read_bytes()
    assert flagged.index(payload) in [b*block for b in journal[2:]]
    assert run("replay-ok")[0]
    clean()

    disk.write_bytes(ordered)
    subprocess.run(["debugfs", "-w", "-R", "set_inode_field / flags 0x4000", disk],
                   check=True, capture_output=True)
    run("flush-cut", 4, 78, "create")
    assert disk.read_bytes().index(payload) in [b*block for b in journal[2:]]
    assert run("replay-ok", op="create")[0]
    clean()

    if version >= 2:
        # Protect the revoke record even when its target no longer belongs
        # to the directory that originally logged it.
        disk.write_bytes(baseline)
        configure(disk, block, version, revoke=True)
        run("flush-cut", 19, 78, "batch")
        batch = disk.read_bytes()
        revoke = batch.index(bytes.fromhex("c03b399800000005"), desc)
        reject(batch, revoke+block-1)
        disk.write_bytes(batch)
        assert run("replay-ok", op="batch")[0] == 6
        clean()
        independent(batch, "/reused", payload)

    # Build a transaction with an independent implementation.
    disk.write_bytes(baseline)
    target = int(subprocess.check_output(["debugfs", "-R", "bmap /hello 0", disk],
                                         stderr=subprocess.DEVNULL))
    (folder/"image").write_bytes(b"other".ljust(block, b"\0"))
    commands = f"journal_open\njournal_write -b {target} image\njournal_close\n"
    subprocess.run(["debugfs", "-w", disk.resolve()], input=commands.encode(),
                   cwd=folder, check=True, capture_output=True)
    assert run("read", op="unlink") == (2, 0, 0)
    # The external transaction changes the data block in place.
    run("replay-ok", op="external")
    assert read("/hello") == b"other"
    clean()
    print(f"ext3 {block} checksum v{version} escaped data, inode policy and interoperability PASS", flush=True)

    if version == 0:
        return
    writes, flushes = map(int, trace.splitlines()[-1].split())
    touched = {int(n)//block*block for n in re.findall(rb"offset=(\d+)", trace)}
    commit_at = trace.split(b"flush-trace: call=4\n")[0].count(b"write-trace:")
    disk.write_bytes(baseline)
    cases = 0
    for replay, snapshot, wc, fc in [(False, baseline, writes, flushes), (True, pending, rw, rf)]:
        for mode, count, status in [("write", wc, 0), ("cut", wc, 77), ("tear", wc, 79),
                                    ("flush", fc, 0), ("flush-cut", fc, 78)]:
            for at in range(1, count+1):
                with disk.open("r+b") as f:
                    for pos in touched:
                        f.seek(pos)
                        f.write(snapshot[pos:pos+block])
                run(("replay-" if replay else "")+mode, at, status)
                expected = replay or (at >= 4 if mode.startswith("flush")
                                      else at-(mode == "write") >= commit_at)
                assert run("replay-ok")[0] == expected, (version, block, mode, at)
                clean()
                assert run("replay-ok") == (expected, 0, 0)
                cases += 1
    print(f"ext3 {block} checksum v{version} {cases} interruption and replay cases PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (1024, 2048, 4096):
        for checksum in range(4):
            with tempfile.TemporaryDirectory(prefix="srvros-jbd-data-") as tmp:
                check(args.driver, Path(tmp), size, checksum)
