"""Large recovery transactions and ext4 fast commits on disposable images."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext3_data import crc32c
from test_ext4 import clean, debugfs


def mount(driver, disk, kind, mode, op, at=0, code=0):
    result = subprocess.run([driver, disk, mode, str(at), op, kind], stdout=subprocess.PIPE)
    assert result.returncode == code, (kind, mode, at, result.returncode)
    return tuple(map(int, result.stdout.split()))


def independent(disk):
    p = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", disk], capture_output=True)
    assert p.returncode in (0, 1), p
    clean(disk)


def fc_area(disk, block):
    def journal(index):
        return int(debugfs(disk, f"bmap <8> {index}"))*block
    header = journal(0)
    with disk.open("rb") as f:
        f.seek(header)
        sb = f.read(1024)
    end = int.from_bytes(sb[16:20], "big")
    reserved = int.from_bytes(sb[84:88], "big") or 256
    return header, end-reserved, journal(end-reserved+1)


def fast_image(disk, block, name, perms, tag=6, change_size=False):
    image = bytearray(disk.read_bytes())
    header, _, first = fc_area(disk, block)
    seq = struct.unpack_from(">I", image, header+24)[0]+1
    image[header+43] |= 32
    ino = int(debugfs(disk, "stat "+name).split()[1])
    table = struct.unpack_from("<I", image, max(block, 2048)+8)[0]
    size = struct.unpack_from("<H", image, 1112)[0]
    pos = table*block+(ino-1)*size
    length = 128+struct.unpack_from("<H", image, pos+128)[0]
    raw = image[pos:pos+length]
    struct.pack_into("<H", raw, 0, 0o100000 | perms)
    if change_size:
        raw[4] ^= 1
    head = struct.pack("<HHII", 9, 8, 0, seq)
    record = struct.pack("<HHI", tag, len(raw)+4, ino)+raw
    data = head+record+struct.pack("<HHI", 8, block-len(head)-len(record)-4, seq)
    data += struct.pack("<I", crc32c(data, 0))
    image[first:first+block] = data.ljust(block, b"\0")
    return image


def fast(driver, folder, block):
    disk, tree = folder/"disk", folder/"tree"
    create(tree, disk, block, kind="ext4")
    disk.unlink()
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", str(block), "-O", "fast_commit",
                    "-I", "256", "-d", tree, disk, "64M"], check=True)
    header, limit, first = fc_area(disk, block)

    def run(mode, at=0, code=0):
        return mount(driver, disk, "ext4", mode, "replace", at, code)

    def reject(data):
        disk.write_bytes(data)
        assert run("reject") == (0, 0) and disk.read_bytes() == data

    original = disk.read_bytes()
    assert run("read") == (0, 0, 0)
    run("flush-cut", 4, 78)
    full = disk.read_bytes()
    assert full[first:first+block] == original[first:first+block]
    pending = fast_image(disk, block, "/Hello", 0o604)
    for bad in (fast_image(disk, block, "/Hello", 0o604, tag=1),
                fast_image(disk, block, "/Hello", 0o604, change_size=True)):
        reject(bad)
    tail = first+16+int.from_bytes(pending[first+14:first+16], "little")
    for off in (first+2, first+18, first+24, tail+4, tail+8):
        bad = pending.copy()
        bad[off] ^= 1
        reject(bad)
    for off, value in [(28, limit), (84, limit+1000), (84, 1)]:
        bad = pending.copy()
        struct.pack_into(">I", bad, header+off, value)
        reject(bad)

    del bad, full

    def verify():
        clean(disk)
        assert debugfs(disk, "cat /data") == b"lower"
        assert b"0604" in debugfs(disk, "stat /nested/link")
        assert debugfs(disk, "cat /Hello") == b"hello"
        assert run("replay-ok") == (1, 0, 0)
        assert disk.read_bytes()[first:first+block] == pending[first:first+block]

    disk.write_bytes(pending)
    run("orphan-ro")
    assert disk.read_bytes() == pending
    after, writes, flushes = run("replay-ok")
    assert after and writes and flushes
    verify()
    for mode, count, code in [("cut", writes, 77), ("tear", writes, 79), ("flush-cut", flushes, 78)]:
        for at in range(1, count+1):
            disk.write_bytes(pending)
            run("replay-"+mode, at, code)
            run("replay-ok")
            verify()
    # Check standalone fast commits against e2fsck as well as SrvrOS.
    # No full descriptor precedes this sequence in the normal ring.
    disk.write_bytes(original)
    alone = fast_image(disk, block, "/Hello", 0o604)
    alone[1120] |= 4
    struct.pack_into("<I", alone, 2044, crc32c(alone[1024:2044]))
    seq = struct.unpack_from("<I", alone, first+8)[0]
    struct.pack_into(">II", alone, header+24, seq, 1)
    disk.write_bytes(alone)
    assert mount(driver, disk, "ext4", "replay-ok", "unlink")[0] == 0
    clean(disk)
    assert b"0604" in debugfs(disk, "stat /Hello")
    disk.write_bytes(alone)
    independent(disk)
    assert b"0604" in debugfs(disk, "stat /Hello")
    # e2fsck 1.47.2 fails to reopen the mixed fixture if its home
    # superblock predates the full transaction. Cut after its first write.
    disk.write_bytes(pending)
    run("replay-cut", 1, 77)
    independent(disk)
    assert b"0604" in debugfs(disk, "stat /Hello")
    # Also compare both implementations from an untouched combined log
    # whose full transaction moves a file without changing free counts.
    disk.write_bytes(original)
    mount(driver, disk, "ext4", "flush-cut", "move", 4, 78)
    moved = fast_image(disk, block, "/Hello", 0o604)
    for external in (False, True):
        disk.write_bytes(moved)
        if external:
            independent(disk)
        else:
            assert mount(driver, disk, "ext4", "replay-ok", "move")[0] == 1
            clean(disk)
        assert debugfs(disk, "cat /nested/moved") == b"lower"
        assert b"0604" in debugfs(disk, "stat /Hello")
    print(f"ext4 {block} fast commit recovery, refusal and independent replay PASS", flush=True)


def large(driver, folder, kind):
    disk, tree = folder/"disk", folder/"tree"
    tree.mkdir()
    (tree/"Hello").write_bytes(b"hello")
    (tree/"hello").write_bytes(b"lower")
    count = 3360
    for i in range(count):
        (tree/f"t{i:04}").write_bytes(b"x"*1024)
    args = ["-O", "fast_commit"] if kind == "ext4" else []
    subprocess.run(["mke2fs", "-q", "-F", "-t", kind, "-b", "1024", "-J", "size=8",
                    "-I", "256", *args, "-d", tree, disk, "64M"], check=True)
    first = int(debugfs(disk, "stat /t0000").split()[1])
    assert int(debugfs(disk, f"stat /t{count-1}").split()[1]) == first+count-1
    commands = [f"set_super_value last_orphan {first}"]
    for i in range(first, first+count):
        commands.append(f"set_inode_field <{i}> size 3")
        if i+1 < first+count:
            commands.append(f"set_inode_field <{i}> dtime @{i+1}")
    subprocess.run(["debugfs", "-w", "-f", "-", disk], input=("\n".join(commands)+"\n").encode(),
                   capture_output=True, check=True)

    def run(mode, at=0, code=0):
        return mount(driver, disk, kind, mode, "many", at, code)

    original = disk.read_bytes()
    run("replay-flush-cut", 4, 78)
    pending = disk.read_bytes()
    after, writes, flushes = run("replay-ok")
    assert not after and writes-2 > 4096 and flushes == 3
    clean(disk)
    assert run("replay-ok") == (0, 0, 0)
    assert debugfs(disk, "cat /t0000") == debugfs(disk, f"cat /t{count-1}") == b"xxx"
    for mode, at, code in [("cut", 4097, 77), ("tear", writes-2, 79), ("flush-cut", 1, 78)]:
        disk.write_bytes(pending)
        run("replay-"+mode, at, code)
        run("replay-ok")
        clean(disk)
    disk.write_bytes(pending)
    independent(disk)
    assert debugfs(disk, "cat /t0000") == b"xxx"
    disk.write_bytes(original)
    run("replay-flush-cut", 3, 78)
    run("replay-ok")
    clean(disk)
    print(f"{kind} {writes-2} recovered blocks in a single transaction PASS", flush=True)


def limits(driver, folder):
    # Revoke-only transactions exercise both independent limits without
    # needing a giant disk or relying on the driver's journal writer.
    disk = folder/"disk"
    create(folder/"tree", disk, 1024, kind="ext3")
    commands = "".join(f"bmap <8> {n}\n" for n in range(266))
    p = subprocess.run(["debugfs", "-f", "-", disk], input=commands.encode(), check=True,
                       capture_output=True)
    slots = [int(line)*1024 for line in p.stdout.splitlines() if line.isdigit()]
    assert len(slots) == 266 and all(slots)
    image = bytearray(disk.read_bytes())
    image[1120] |= 4
    struct.pack_into(">II", image, slots[0]+24, 17, 1)
    struct.pack_into(">I", image, slots[0]+40, 1)
    for distinct, total, accept in [(16385, 16385, False), (16384, 65537, False),
                                    (16384, 65536, True)]:
        pos = 1
        for start in range(0, total, 252):
            n = min(total-start, 252)
            struct.pack_into(">IIII", image, slots[pos], 0xc03b3998, 5, 17, 16+4*n)
            for i in range(n):
                struct.pack_into(">I", image, slots[pos]+16+4*i, 8192+(start+i)%distinct)
            pos += 1
        struct.pack_into(">III", image, slots[pos], 0xc03b3998, 2, 17)
        image[slots[pos+1]:slots[pos+1]+1024] = bytes(1024)
        disk.write_bytes(image)
        if accept:
            assert mount(driver, disk, "ext3", "replay-ok", "unlink") == (0, 2, 3)
            clean(disk)
        else:
            assert mount(driver, disk, "ext3", "reject", "unlink") == (0, 0)
            assert disk.read_bytes() == image
    print("ext3 distinct target and combined record limits PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        limits(args.driver, Path(tmp))
    for kind in ("ext3", "ext4"):
        with tempfile.TemporaryDirectory() as tmp:
            large(args.driver, Path(tmp), kind)
    for block in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory() as tmp:
            fast(args.driver, Path(tmp), block)
