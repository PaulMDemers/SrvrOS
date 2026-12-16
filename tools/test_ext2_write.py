"""Write disposable ext2 volumes, then check them with independent readers."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from test_ext2 import create


def check(driver, folder, block, legacy):
    image = folder/"disk.img"
    create(folder/"tree", image, block, legacy)
    baseline = image.read_bytes()

    def attempt(mode, at=0, status=0, op="overwrite"):
        result = subprocess.run([driver, image, mode, str(at), op], stdout=subprocess.PIPE)
        assert result.returncode == status, (op, mode, at, result.returncode)
        if not status:
            return tuple(map(int, result.stdout.split()))

    def read(path):
        return subprocess.check_output(["debugfs", "-R", f'cat "{path}"', image], stderr=subprocess.DEVNULL)

    def clean():
        subprocess.run(["e2fsck", "-fn", image], check=True, stdout=subprocess.DEVNULL)

    attempt("moves")
    clean()
    assert read("/archive/tree/Long name.txt") == b"nested"
    assert read("/archive/tree/link") == read("/data") == b"replacement payload"
    assert read("/Hello") == b"lower"
    print(f"ext2 {block} directory moves, replacement, hard links and remount PASS", flush=True)
    image.write_bytes(baseline)
    attempt("exercise")
    clean()
    pattern = bytes((i*19+5) & 255 for i in range(256))
    assert read("/folder/moved file") == pattern*20480+pattern[:37]
    for path in ("/data", "/nested/link", "/nested/empty"):
        assert read(path) == b"replacement payload"
    assert read("/hello") == b"lower"
    print(f"ext2 {block} revision {int(not legacy)} writes, remount, debugfs and e2fsck PASS", flush=True)
    if legacy:
        return
    desc = max(2048, block)
    table = struct.unpack_from("<I", baseline, desc+8)[0]*block
    inode = struct.unpack_from("<H", baseline, 1024+88)[0]
    root = struct.unpack_from("<I", baseline, table+inode+40)[0]*block
    pos = root
    while pos < root+block:
        ino, span, length = struct.unpack_from("<IHB", baseline, pos)
        if baseline[pos+8:pos+8+length] == b"data":
            break
        pos += span
    assert pos < root+block
    for offset, mask, mode in [(desc+14, 1, "reject"), (desc+16, 1, "reject"),
                               (1024+16, 1, "reject"), (1024+58, 1, "reject"),
                               (table+(ino-1)*inode+32, 16, "protected"),
                               (table+(ino-1)*inode+32, 32, "protected")]:
        damaged = bytearray(baseline)
        damaged[offset] ^= mask
        image.write_bytes(damaged)
        attempt(mode)
        assert image.read_bytes() == damaged
    operations = ["overwrite", "replace", "tree", "dir-replace"]
    if block == 1024:
        operations.extend(["create", "mkdir", "move", "unlink"])
    for op in operations:
        image.write_bytes(baseline)
        writes, flushes = attempt("normal", op=op)
        clean()
        faults = [("write", writes, 0), ("cut", writes, 77),
                  ("flush", flushes, 0), ("flush-cut", flushes, 78)]
        if op in ("overwrite", "replace", "tree", "dir-replace"):
            faults.append(("tear", writes, 79))
        for mode, count, status in faults:
            for at in range(1, count+1):
                image.write_bytes(baseline)
                attempt(mode, at, status, op)
                with image.open("rb") as f:
                    f.seek(1024+58)
                    state = int.from_bytes(f.read(2), "little")
                if state == 1:
                    clean()
                    if op == "overwrite":
                        assert read("/hello") in (b"lower", b"replacement payload")
                else:
                    assert state == 0
                    attempt("reject")
                assert read("/Hello") == b"hello"
        cases = sum(n for _, n, _ in faults)
        print(f"ext2 {block} {op} {cases} failure and interruption cases PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", required=True)
    args = parser.parse_args()
    for size, legacy in ((1024, False), (2048, False), (4096, False), (1024, True)):
        with tempfile.TemporaryDirectory(prefix="srvros-ext2-write-") as tmp:
            check(args.driver, Path(tmp), size, legacy)
