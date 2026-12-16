"""Read-only ext2 integration with disposable e2fsprogs images."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def create(root, image, block, legacy=False):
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
    command = ["mke2fs", "-q", "-F", "-t", "ext2", "-b", str(block), "-g", "4096"]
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


def check(driver, folder, block, legacy):
    image = folder/"volume.img"
    create(folder/"tree", image, block, legacy)
    original = image.read_bytes()

    def attempt(mode, **env):
        before = hashlib.sha256(image.read_bytes()).digest()
        subprocess.run([driver, image, mode, str(block)], check=True, env={**os.environ, **env})
        assert hashlib.sha256(image.read_bytes()).digest() == before

    attempt("read")
    print(f"ext2 {block} revision {0 if legacy else 1} reads, claims, immutability PASS", flush=True)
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

    for label, offset, value in [
        ("free root block", *clear_bit(block_map, root_bit)),
        ("free root inode", *clear_bit(inode_map, 1)),
        ("incorrect links", data+26, bytes([2, 0])),
        ("directory cycle", entries[b"nested"][1], bytes([2, 0, 0, 0])),
        ("dirty", 1024+58, bytes(2)), ("journal", 1024+92, b"\x04"),
        ("extents", 1024+96, b"\x40"), ("truncated", 1024+4, b"\xff"*4),
        ("inode table", desc+8, bytes(4)), ("dotdot", directory+12, bytes(4)),
        ("short record", directory+4, bytes(2)), ("slash", entries[b"hello"][1]+8, b"/"),
        ("bad inode", entries[b"hello"][1], b"\xff"*4), ("symlink", data+1, b"\xa1"),
        ("cross-link", data+40, original[root+40:root+44]),
        ("metadata", data+40, original[desc+8:desc+12]),
        ("invalid indirect", single, b"\xff"*4),
        ("indirect cycle", double, original[data+92:data+96]),
    ]:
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
        for kind in ("ext3", "ext4"):
            image.unlink()
            subprocess.run(["mke2fs", "-q", "-F", "-t", kind, image, "32M"], check=True)
            attempt("reject")
    print(f"ext2 {block} damaged and unsupported media refusal PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size, legacy in ((1024, False), (2048, False), (4096, False), (1024, True)):
        with tempfile.TemporaryDirectory(prefix="srvros-ext2-") as tmp:
            check(args.driver, Path(tmp), size, legacy)
