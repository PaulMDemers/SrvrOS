"""Read-only indexed ext4 directories and symbolic links."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext4 import clean, debugfs


def indexed(tree, disk, block, checksums=True, names=620):
    create(tree, disk, block, kind="ext4")
    directory = tree/"index"
    directory.mkdir()
    # Long components force an interior index level with 1 KiB blocks.
    for i in range(names):
        (directory/(str(i)+"x"*212)).write_bytes(b"X")
    (directory/"entry").write_bytes(b"indexed")
    for name, target in [
        ("short", "Hello"), ("long", "./"*40+"Hello"), ("absolute", "/index/entry"),
        ("indir", "index"), ("index/up", "../Hello"), ("chain", "short"),
        ("via", "indir/../Hello"), ("root", "/"), ("loose", "missing"),
        ("loop", "loop"), ("a", "b"), ("b", "a"), ("notdir", "Hello/"),
        ("out", "/outside"), ("escape", "../outside"),
    ]:
        (tree/name).symlink_to(target)
    disk.unlink()
    opts = "metadata_csum" if checksums else "^metadata_csum,^metadata_csum_seed"
    subprocess.run(["mke2fs", "-q", "-t", "ext4", "-F", "-b", str(block), "-O", opts,
                    "-d", tree, disk, "32M"], check=True)
    result = subprocess.run(["e2fsck", "-fyD", disk], capture_output=True)
    assert result.returncode in (0, 1), result.stderr
    clean(disk)
    assert b"0x81000" in debugfs(disk, "stat /index")


def check(driver, folder, block, checksums):
    disk = folder/"volume.img"
    indexed(folder/"tree", disk, block, checksums)

    def attempt(mode, **env):
        before = hashlib.sha256(disk.read_bytes()).digest()
        subprocess.run([driver, disk, mode, str(block), "ext4"], check=True,
                       env={**os.environ, **env})
        assert hashlib.sha256(disk.read_bytes()).digest() == before

    attempt("links")
    original = disk.read_bytes()

    def offset(path, logical=0):
        return int(debugfs(disk, f"bmap {path} {logical}"))*block

    root = offset("/index")
    depth = original[root+30]
    assert depth == (block == 1024)
    first = offset("/index", struct.unpack_from("<I", original, root+36)[0])
    leaf = offset("/index", struct.unpack_from("<I", original, first+12)[0]) if depth else first
    long_link = offset("/long")
    attempt("reject", SRVROS_FAIL_READ_OFFSET=str(first))
    attempt("reject", SRVROS_FAIL_READ_OFFSET=str(long_link))

    def reject(at, data):
        assert original[at:at+len(data)] != data
        with disk.open("r+b") as f:
            f.seek(at)
            f.write(data)
        attempt("reject")
        with disk.open("r+b") as f:
            f.seek(at)
            f.write(original[at:at+len(data)])

    reject(long_link, b"\0")
    if checksums:
        for base in {root, first, leaf}:
            pos = base+block-1
            reject(pos, bytes([original[pos] ^ 1]))
    else:
        reject(root+30, b"\x02")  # unsupported depth
        reject(root+32, bytes(2))  # bad capacity
        reject(root+34, bytes(2))  # empty index
        reject(root+36, bytes(4))  # root cycle
        reject(root+44, original[root+36:root+40])  # duplicate child
        reject(root+36, b"\xff"*4)
        reject(leaf+4, bytes(2))
        if depth:
            reject(first+12, original[root+36:root+40])  # interior cycle
            reject(first+16, b"\xff"*4)  # unordered separators
    clean(disk)
    print(f"ext4 {block} metadata_csum={checksums} HTree depth {depth}, links and refusal PASS",
          flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size in (1024, 2048, 4096):
        for checksums in (True, False):
            with tempfile.TemporaryDirectory(prefix="srvros-ext4-links-") as tmp:
                check(args.driver, Path(tmp), size, checksums)
