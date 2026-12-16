"""Read-only ext2 and ext3 integration with disposable e2fsprogs images."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def create(root, image, block, legacy=False, kind="ext2"):
    root.mkdir()
    (root/"nested").mkdir()
    (root/"Hello").write_bytes(b"hello")
    (root/"hello").write_bytes(b"lower")
    os.link(root/"Hello", root/"nested/link")
    (root/"nested/Long name.txt").write_bytes(b"nested")
    (root/"nested/empty").touch()
    pattern = bytes((i*13+7) & 255 for i in range(256))
    (root/"data").write_bytes(pattern*20480+pattern[:27])
    with (root/"sparse").open("wb") as f:
        f.seek(5*1024*1024+26)
        f.write(b"*")
    command = ["mke2fs", "-q", "-F", "-t", kind, "-b", str(block), "-g", "4096"]
    if legacy:
        # Newer e2fsprogs replaced -r with an extended option.
        help_text = subprocess.run(["mke2fs", "-h"], capture_output=True, env={**os.environ, "LC_ALL": "C"})
        command += ["-r", "0"] if b"-r " in help_text.stderr else ["-E", "revision=0"]
        command += ["-I", "128"]
    subprocess.run([*command, "-d", root, image, "32M"], check=True)
    with image.open("rb") as f:
        f.seek(1024+76)
        assert int.from_bytes(f.read(4), "little") == (0 if legacy else 1)
    subprocess.run(["e2fsck", "-fn", image], check=True, stdout=subprocess.DEVNULL)


def check(driver, folder, block, legacy, kind):
    image = folder/"volume.img"
    create(folder/"tree", image, block, legacy, kind)
    original = image.read_bytes()

    def attempt(mode, **env):
        before = hashlib.sha256(image.read_bytes()).digest()
        subprocess.run([driver, image, mode, str(block), kind], check=True, env={**os.environ, **env})
        assert hashlib.sha256(image.read_bytes()).digest() == before

    attempt("read")
    print(f"{kind} {block} revision {0 if legacy else 1} reads, claims, immutability PASS", flush=True)
    if legacy:
        return
    desc = max(block, 2048)
    table = struct.unpack_from("<I", original, desc+8)[0]*block
    inode = struct.unpack_from("<H", original, 1024+88)[0]
    root = table+inode
    directory = struct.unpack_from("<I", original, root+40)[0]*block
    entries = {}
    pos = directory
    while pos < directory+block:
        number, length, n = struct.unpack_from("<IHB", original, pos)
        entries[original[pos+8:pos+8+n]] = (table+(number-1)*inode, pos)
        pos += length
    data = entries[b"data"][0]
    single = struct.unpack_from("<I", original, data+88)[0]*block
    double = struct.unpack_from("<I", original, data+92)[0]*block
    attempt("reject", SRVROS_FAIL_READ_OFFSET=str(single))
    block_map, inode_map = struct.unpack_from("<II", original, desc)
    first = struct.unpack_from("<I", original, 1024+20)[0]
    root_bit = directory//block-first

    def clear_bit(bitmap, index):
        offset = bitmap*block+index//8
        mask = 1 << (index % 8)
        assert original[offset] & mask
        return offset, bytes([original[offset] & ~mask])

    cases = [
        ("free root block", *clear_bit(block_map, root_bit)),
        ("free root inode", *clear_bit(inode_map, 1)),
        ("incorrect links", data+26, bytes([2, 0])),
        ("directory cycle", entries[b"nested"][1], bytes([2, 0, 0, 0])),
        ("dirty", 1024+58, bytes(2)), ("journal feature", 1024+92, bytes([original[1024+92] ^ 4])),
        ("extents", 1024+96, b"\x40"), ("truncated", 1024+4, b"\xff"*4),
        ("inode table", desc+8, bytes(4)), ("dotdot", directory+12, bytes(4)),
        ("short record", directory+4, bytes(2)), ("slash", entries[b"hello"][1]+8, b"/"),
        ("bad inode", entries[b"hello"][1], b"\xff"*4), ("symlink", data+1, b"\xa1"),
        ("cross-link", data+40, original[root+40:root+44]),
        ("metadata", data+40, original[desc+8:desc+12]),
        ("invalid indirect", single, b"\xff"*4),
        ("indirect cycle", double, original[data+92:data+96]),
    ]
    if kind == "ext3":
        journal = table+7*inode
        jbd = struct.unpack_from("<I", original, journal+40)[0]*block
        attempt("reject", SRVROS_FAIL_READ_OFFSET=str(jbd))
        cases += [
            ("needs recovery", 1024+96, b"\x06"), ("orphan", 1024+232, b"\x0b"),
            ("external device", 1024+228, b"\x01"), ("external UUID", 1024+208, b"x"),
            ("journal inode number", 1024+224, b"\x02"),
            ("free journal inode", *clear_bit(inode_map, 7)),
            ("missing journal block", journal+44, bytes(4)),
            ("journal alias", data+40, original[journal+44:journal+48]),
            ("journal indirect alias", data+40, original[journal+88:journal+92]),
            ("exposed journal", entries[b"hello"][1], struct.pack("<I", 8)),
            ("JBD magic", jbd, bytes(4)), ("JBD version", jbd+4, bytes(4)),
            ("block size", jbd+12, bytes(4)), ("length", jbd+16, bytes(4)),
            ("first", jbd+20, bytes(4)), ("pending transactions", jbd+31, b"x"),
            ("journal error", jbd+35, b"x"), ("feature", jbd+43, b"x"),
            ("journal UUID", jbd+48, bytes([original[jbd+48] ^ 1])),
            ("shared journal", jbd+67, b"\x02"),
        ]
    for label, offset, value in cases:
        with image.open("r+b") as f:
            f.seek(offset)
            f.write(value)
        try:
            attempt("reject")
        except Exception:
            print("unexpected admission", label)
            raise
        with image.open("r+b") as f:
            f.seek(offset)
            f.write(original[offset:offset+len(value)])
    if block == 4096:
        image.unlink()
        subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", image, "32M"], check=True)
        attempt("ext4-only")
    print(f"{kind} {block} damaged and unsupported media refusal PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    parser.add_argument("--ext3", action="store_true")
    args = parser.parse_args()
    kind = "ext3" if args.ext3 else "ext2"
    for size, legacy in ((1024, False), (2048, False), (4096, False), (1024, True)):
        if legacy and args.ext3:
            continue
        with tempfile.TemporaryDirectory(prefix=f"srvros-{kind}-") as tmp:
            check(args.driver, Path(tmp), size, legacy, kind)
