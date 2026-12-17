"""Exercise ext4 fast commit range and namespace replay on disposable media."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext4 import clean, debugfs
from test_ext3_data import crc32c
from test_ext_recovery import fc_area, independent, mount


def tlv(tag, value):
    return struct.pack("<HH", tag, len(value))+value


def entry(tag, parent, ino, name):
    return tlv(tag, struct.pack("<II", parent, ino)+name.encode())


def add(ino, logical, phys, length=1):
    return tlv(1, struct.pack("<IIHHI", ino, logical, length, 0, phys))


def remove(ino, logical, length):
    return tlv(2, struct.pack("<III", ino, logical, length))


def fixture(tree, disk, block):
    tree.mkdir()
    (tree/"Hello").write_bytes(b"hello")
    (tree/"hello").write_bytes(b"lower")
    (tree/"gone").write_bytes(b"retire")
    (tree/"vacant").mkdir()
    (tree/"nested").mkdir()
    # More than four leaf blocks at 1 KiB, with holes and an unwritten run.
    (tree/"fragment").write_bytes((b"f"*block+bytes(block))*360)
    (tree/"target").write_bytes(b"x"*(4*block))
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", str(block), "-O", "fast_commit",
                    "-I", "256", "-d", tree, disk, "64M"], check=True)
    debugfs(disk, "fallocate /fragment 1 1", True)
    assert b"[u]" in debugfs(disk, "stat /fragment")
    clean(disk)
    header, _, first = fc_area(disk, block)
    fresh = int(debugfs(disk, "ffi").split()[-1])
    blocks = list(map(int, debugfs(disk, "ffb 4").split()[-4:]))
    image = bytearray(disk.read_bytes())
    table = struct.unpack_from("<I", image, max(block, 2048)+8)[0]
    image[1120] |= 4
    struct.pack_into("<I", image, 2044, crc32c(image[1024:2044]))
    image[header+43] |= 32
    struct.pack_into(">II", image, header+24, 17, 1)
    for b, data in zip(blocks, (b"created", b"mapped", b"hidden", b"spare")):
        image[b*block:(b+1)*block] = data.ljust(block, b"\0")

    def ino(path):
        return int(debugfs(disk, "stat "+path).split()[1])

    def snapshot(number, source, size, links=1):
        pos = table*block+(source-1)*256
        raw = image[pos:pos+128+struct.unpack_from("<H", image, pos+128)[0]]
        struct.pack_into("<I", raw, 4, size)
        struct.pack_into("<H", raw, 26, links)
        return tlv(6, struct.pack("<I", number)+raw)

    nested, target, box = ino("/nested"), ino("/target"), fresh+1
    ranges = [add(target, 0, blocks[1]), remove(target, 1, 1), add(target, 2, blocks[2], 32769),
              snapshot(target, target, 4*block)]
    create = [snapshot(fresh, ino("/hello"), 7), add(fresh, 0, blocks[0]),
              entry(3, 2, fresh, "new")]
    names = [snapshot(box, nested, block, 2), entry(3, 2, box, "box"),
             entry(4, box, fresh, "moved"), entry(5, 2, fresh, "new"),
             entry(4, nested, ino("/Hello"), "alias"),
             entry(5, 2, ino("/gone"), "gone"), entry(5, 2, ino("/vacant"), "vacant")]
    fragment = ino("/fragment")
    records = ranges+create+names+[remove(fragment, 0, 1), add(fragment, 718, blocks[3]),
                                   snapshot(fragment, fragment, 720*block)]

    def pack(items):
        body = tlv(9, struct.pack("<II", 0, 17))+b"".join(items)
        body += struct.pack("<HHI", 8, block-len(body)-4, 17)
        assert len(body)+4 <= block
        body += struct.pack("<I", crc32c(body, 0))
        image[first:first+block] = body.ljust(block, b"\0")
        disk.write_bytes(image)

    pack(records)
    return pack, records, target, blocks, fresh


def verify(disk, block):
    clean(disk)
    assert debugfs(disk, "cat /target") == b"mapped".ljust(3*block, b"\0")+b"x"*block
    assert b"[u]" in debugfs(disk, "stat /fragment")
    assert debugfs(disk, "cat /fragment") == (bytes(2*block)+(b"f"*block+bytes(block))*358+
                                               b"spare".ljust(2*block, b"\0"))
    assert debugfs(disk, "cat /box/moved") == b"created"
    assert debugfs(disk, "cat /nested/alias") == b"hello"
    for name in ("/gone", "/vacant", "/new"):
        assert not debugfs(disk, "stat "+name)


def check(driver, folder, block):
    disk = folder/"disk"
    pack, records, target, blocks, fresh = fixture(folder/"tree", disk, block)

    def run(mode, at=0, code=0):
        return mount(driver, disk, "ext4", mode, "unlink", at, code)

    run("orphan-ro")
    after, writes, flushes = run("replay-ok")
    assert not after and writes and flushes
    verify(disk, block)
    assert run("replay-ok") == (0, 0, 0)
    print(f"ext4 {block} fast commit mapping, create, link, move, unlink and directory recovery PASS", flush=True)
    # Cross-check data ranges and new files with a separate implementation.
    for subset, path, expected in [(records[:4], "/target", b"mapped".ljust(3*block, b"\0")+b"x"*block),
                                   (records[4:7], "/new", b"created")]:
        pack(subset)
        independent(disk)
        assert debugfs(disk, "cat "+path) == expected

    # Truncate to one block, then independently test growth into a new
    # initialized range on a wide, checksummed JBD2 journal.
    header, _, _ = fc_area(disk, block)
    for size, change, expected in [(block, remove(target, 1, 3), b"x"*block),
                                   (4*block+5, add(target, 4, blocks[3]), b"x"*(4*block)+b"spare")]:
        snapshot = bytearray(records[3])
        struct.pack_into("<I", snapshot, 12, size)
        pack([change, snapshot])
        with disk.open("r+b") as f:
            f.seek(header)
            sb = bytearray(f.read(1024))
            sb[43] |= 19
            sb[80] = 4
            struct.pack_into(">I", sb, 252, 0)
            struct.pack_into(">I", sb, 252, crc32c(sb))
            f.seek(header)
            f.write(sb)
        run("replay-flush-cut", 3, 78)
        run("replay-ok")
        clean(disk)
        assert debugfs(disk, "cat /target") == expected
    for bad in [add(target, 0, 1), add(target, 0, blocks[0]), add(target, 4, blocks[3]),
                remove(target, 0, 0), entry(4, 2, fresh, ".."), entry(4, 2, fresh, "Hello"),
                entry(5, 2, fresh, "Hello"), entry(5, 2, 8, "journal"),
                entry(4, fresh, target, "file"), entry(3, 2, fresh, "twice")]:
        pack(records+[bad])
        before = disk.read_bytes()
        assert run("reject") == (0, 0) and disk.read_bytes() == before

    # The switch to full JBD2 must happen after its commit and before
    # checkpoint. Independently recover that exact replacement transaction.
    pack(records)
    run("replay-flush-cut", 3, 78)
    independent(disk)
    verify(disk, block)
    for mode, count, code in [("cut", writes, 77), ("tear", writes, 79), ("write", writes, 0),
                              ("flush-cut", flushes, 78), ("flush", flushes, 0)]:
        for at in range(1, count+1):
            pack(records)
            run("replay-"+mode, at, code)
            run("replay-ok")
            verify(disk, block)
    print(f"ext4 {block} fast commit refusal, independent replay and {3*writes+2*flushes} faults PASS", flush=True)


def mixed(driver, folder, block):
    disk = folder/"disk"
    pack, records, target, blocks, fresh = fixture(folder/"tree", disk, block)
    header, _, _ = fc_area(disk, block)
    # First place an ordinary move in the JBD2 ring, then add a fast
    # commit at the following transaction ID using the same inode table.
    image = bytearray(disk.read_bytes())
    image[1120] &= ~4
    struct.pack_into("<I", image, 2044, crc32c(image[1024:2044]))
    image[header+43] &= ~32
    struct.pack_into(">II", image, header+24, 16, 0)
    disk.write_bytes(image)
    mount(driver, disk, "ext4", "flush-cut", "move", 4, 78)
    pending = bytearray(disk.read_bytes())
    pending[header+43] |= 32
    for at in (1, 2, 3):
        disk.write_bytes(pending)
        mount(driver, disk, "ext4", "replay-flush-cut", "move", at, 78)
        assert mount(driver, disk, "ext4", "replay-ok", "move")[0] == 1
        verify(disk, block)
        assert debugfs(disk, "cat /nested/moved") == b"lower"
    pack(records)
    full_ring(driver, disk, block)
    print(f"ext4 {block} mixed commit handoff and insufficient ring space PASS", flush=True)


def full_ring(driver, disk, block):
    # Pack the normal ring with committed revoke records. Preserve the
    # original end marker and refuse the promotion if it will not fit.
    header, end, _ = fc_area(disk, block)
    pending = bytearray(disk.read_bytes())
    pending[header+43] |= 1
    struct.pack_into(">I", pending, header+24, 16)
    commands = "".join(f"bmap <8> {i}\n" for i in range(1, end))
    p = subprocess.run(["debugfs", "-f", "-", disk], input=commands.encode(),
                       capture_output=True, check=True)
    slots = [int(line)*block for line in p.stdout.splitlines() if line.isdigit()]
    assert len(slots) == end-1 and all(slots)
    for slot in slots[:-2]:
        struct.pack_into(">IIII", pending, slot, 0xc03b3998, 5, 16, 16)
    struct.pack_into(">III", pending, slots[-2], 0xc03b3998, 2, 16)
    pending[slots[-1]:slots[-1]+block] = bytes(block)
    disk.write_bytes(pending)
    assert mount(driver, disk, "ext4", "reject", "unlink") == (0, 0)
    assert disk.read_bytes() == pending


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for block in (1024, 2048, 4096):
        with tempfile.TemporaryDirectory() as tmp:
            check(args.driver, Path(tmp), block)
        with tempfile.TemporaryDirectory() as tmp:
            mixed(args.driver, Path(tmp), block)
