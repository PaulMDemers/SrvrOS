"""Validate allocation and retirement of fragmented extent trees with e2fsprogs."""
import struct
import subprocess
from test_ext3_large import pattern
from test_ext4 import clean, debugfs


def trees(driver, folder, disk, block, baseline):
    def run(mode, size, at=0, code=0, op="large-create"):
        p = subprocess.run([driver, disk, mode, str(at), op, "ext4", str(size)], capture_output=True)
        assert p.returncode == code, (mode, size, at, p.stderr)
        if not code:
            return tuple(map(int, p.stdout.split()))

    disk.write_bytes(baseline)
    huge = folder/"huge"
    with huge.open("wb") as f:
        f.seek(65*1024*1024)
        f.write(b"tail")
    debugfs(disk, f"write {huge} /huge", True)
    run("range", 0)
    clean(disk)
    disk.write_bytes(baseline)
    # The last few contiguous blocks cannot satisfy the request. Punch
    # alternating holes in an existing file to force hundreds of extents.
    free = struct.unpack_from("<I", baseline, 1024+12)[0]
    filler = folder/"pad"
    filler.write_bytes(b"x"*((free-96)*block))
    debugfs(disk, f"write {filler} /pad", True)
    commands = "".join(f"punch /data {i} {i}\n" for i in range(0, 1200, 2))
    subprocess.run(["debugfs", "-w", disk], input=commands.encode(), check=True, capture_output=True)
    clean(disk)
    original = disk.read_bytes()
    length = 480*block-3
    for cut in (3, 4):
        disk.write_bytes(original)
        run("flush-cut", length, cut, 78)
        assert run("replay-ok", length)[0] == (cut == 4)
        clean(disk)
    assert debugfs(disk, "cat /large") == pattern(length)
    stat = debugfs(disk, "stat /large")
    assert b"(ETB0)" in stat and (block != 1024 or b"(ETB1)" in stat), stat[:512]
    assert run("read", length) == (1, 0, 0)
    # Shrink back to the inline root. The offline check detects leaked
    # index blocks, double frees and incorrect i_blocks accounting.
    run("normal", 127)
    assert debugfs(disk, "cat /large") == pattern(127)
    assert b"(ETB" not in debugfs(disk, "stat /large")
    clean(disk)
    print(f"ext4 {block} external extent creation, replay and retirement PASS", flush=True)

    disk.write_bytes(baseline)
    debugfs(disk, "fallocate /sparse 4 5", True)
    assert b"[u]" in debugfs(disk, "stat /sparse")
    run("exercise", 0)
    clean(disk)
    for hard in (False, True):
        disk.write_bytes(baseline)
        if hard:
            debugfs(disk, "set_inode_field /Hello flags 0x84000", True)
        else:
            subprocess.run(["tune2fs", "-o", "journal_data", disk], capture_output=True, check=True)
        full = disk.read_bytes()
        op = "large-hard" if hard else "large-create"
        for cut in (4, 11, 18):
            disk.write_bytes(full)
            run("flush-cut", 64*block+1, cut, 78, op)
            assert run("replay-ok", 64*block+1, op=op)[0] == (cut == 18)
            clean(disk)
        assert debugfs(disk, "cat "+("/nested/link" if hard else "/large")) == pattern(64*block+1)
    print(f"ext4 {block} unwritten retirement and staged full data recovery PASS", flush=True)
