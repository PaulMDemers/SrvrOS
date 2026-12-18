"""Indexed directories and symbolic links on the ext family."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create
from test_ext4 import clean, debugfs


def indexed(tree, disk, block, checksums=True, names=620, kind="ext4", algorithm=None, fast=False):
    create(tree, disk, block, kind=kind)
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
    if fast:
        opts += ",fast_commit"
    features = ["-O", opts] if kind == "ext4" else []
    subprocess.run(["mke2fs", "-q", "-t", kind, "-F", "-b", str(block), *features,
                    "-d", tree, disk, "64M" if fast else "32M"], check=True)
    if algorithm:
        debugfs(disk, "set_super_value def_hash_version "+algorithm, True)
    result = subprocess.run(["e2fsck", "-fyD", disk], capture_output=True)
    assert result.returncode in (0, 1), result.stderr
    clean(disk)
    assert (b"0x81000" if kind == "ext4" else b"0x1000") in debugfs(disk, "stat /index")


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


def root_count(tree):
    return int(tree.split(b"Number of entries (count): ")[1].splitlines()[0])


def interrupted_insert(driver, disk, block, kind, interior=False):
    original = disk.read_bytes()
    commit = 2 if kind == "ext2" else 4
    trace = subprocess.check_output([driver, disk, "normal", "0", "indexed-link", kind])
    writes, flushes = map(int, trace.split())
    assert flushes >= commit
    cases = [("flush-cut", i, 78) for i in range(1, flushes+1)]
    if block == 1024 and os.getenv("SRVROS_HTREE_WRITE_CUTS") == "1":
        for mode, code in (("cut", 77), ("tear", 79)):
            cases.extend((mode, i, code) for i in range(1, writes+1))
    for mode, cut, code in cases:
        disk.write_bytes(original)
        attempt = subprocess.run([driver, disk, mode, str(cut), "indexed-link", kind])
        assert attempt.returncode == code, (kind, interior, mode, cut)
        state = subprocess.check_output([driver, disk, "replay-ok", "0", "indexed-link", kind])
        after = int(state.split()[0])
        assert after in (0, 1)
        if mode == "flush-cut":
            assert after == (cut >= commit)
        clean(disk)
        if block == 1024:
            tree = debugfs(disk, "htree_dump /index")
            assert f"Indirect levels: {1 if interior else after}".encode() in tree
            if interior:
                assert root_count(tree) == after+1
    disk.write_bytes(original)
    print(f"{kind} {block} interior={interior} {len(cases)} indexed insertion interruptions PASS",
          flush=True)


def writable_links(driver, folder, block):
    for kind in ("ext2", "ext3", "ext4"):
        disk = folder/(kind+"-indexed.img")
        # Four 224-byte names per 1 KiB leaf. Fill every root slot so
        # the interrupted insertion has to promote the root as well.
        names = 4*(123 if kind == "ext4" else 124) if block == 1024 else 36
        indexed(folder/(kind+"-indexed"), disk, block, names=names, kind=kind)
        interrupted_insert(driver, disk, block, kind)
        subprocess.run([driver, disk, "links", "0", "links", kind], check=True)
        clean(disk)
        assert debugfs(disk, "cat /index/new") == b"replacement payload"
        assert b"../Hello" in debugfs(disk, "stat /index/moved")
        assert b"Root node dump" in debugfs(disk, "htree_dump /index")
        if block == 1024:
            disk.unlink()
            # Fill one interior node. Split it under full data journaling.
            indexed(folder/(kind+"-inner"), disk, block, kind=kind,
                    names=4*(126 if kind == "ext4" else 127))
            if kind != "ext2":
                subprocess.run(["tune2fs", "-o", "journal_data", disk], check=True)
            interrupted_insert(driver, disk, block, kind, interior=True)
            disk.unlink()
            algo = {"ext2": "legacy", "ext3": "tea", "ext4": "half_md4"}[kind]
            indexed(folder/(kind+"-grow"), disk, block, names=36, kind=kind, algorithm=algo)
            version = {"legacy": 0, "half_md4": 1, "tea": 2}[algo]
            assert f"Hash Version: {version}".encode() in debugfs(disk, "htree_dump /index")
            subprocess.run([driver, disk, "grow-index", "0", "links", kind], check=True)
            clean(disk)
            tree = debugfs(disk, "htree_dump /nested/moved")
            assert b"Indirect levels: 1" in tree
            assert root_count(tree) > 1
            assert debugfs(disk, "cat /nested/moved/entry") == b"indexed"
        print(f"{kind} {block} indexed edits and symbolic link lifecycle PASS", flush=True)
