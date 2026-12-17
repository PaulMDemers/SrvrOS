"""Run SrvrOS host drivers against disposable files on an explicit Linux mount."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from exfat_test_image import ExfatFixture, check_clean_image
from test_ext2 import create
from test_fat import create as create_fat, run
from test_fat_write import read


def discard_cache(image):
    with image.open("r+b") as disk:
        os.fsync(disk.fileno())
        os.posix_fadvise(disk.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)


def exercise(folder, local, exfat_driver):
    disk = folder/"exfat.img"
    with disk.open("xb") as image:
        image.truncate(64*1024*1024)
    run("mkfs.exfat", "-c", "65536", disk)
    run(exfat_driver, disk, "1048576", "ok")
    discard_cache(disk)
    check_clean_image(disk)
    payload = ExfatFixture(disk.read_bytes()).read("stream.bin")
    assert payload == bytes((i*29+(i >> 13)+17) & 255 for i in range(1048576))
    print("exfat stream and readback PASS", flush=True)

    for kind in ("ext2", "ext3", "ext4"):
        disk = folder/(kind + ".img")
        create(local/kind, disk, 1024, kind=kind)

        def attempt(mode, at=0, code=0):
            result = subprocess.run(["build/tests/ext2-write-host", disk, mode, str(at),
                                     "replace", kind], stdout=subprocess.PIPE)
            assert result.returncode == code, (kind, mode, result.returncode)
            discard_cache(disk)
            return tuple(map(int, result.stdout.split()))

        attempt("flush-cut", 2 if kind == "ext2" else 4, 78)
        assert attempt("read") == (1 if kind == "ext2" else 2, 0, 0)
        after, writes, flushes = attempt("replay-ok")
        assert after == 1 and writes and flushes
        assert attempt("read") == (1, 0, 0)
        run("e2fsck", "-fn", disk)
        assert subprocess.check_output(["debugfs", "-R", "cat /data", disk]) == b"lower"
        print(kind, "commit interruption, replay and readback PASS", flush=True)

    for bits in (12, 16, 32):
        disk = folder/f"fat{bits}.img"
        create_fat(disk, bits)
        anchor = local/"anchor"
        anchor.write_bytes(b"anchor")
        for name in ("LOCKED.TXT", "OLD.BIN"):
            run("mcopy", "-i", disk, anchor, "::"+name)
        run("mattrib", "-i", disk, "+r", "::LOCKED.TXT")
        run("build/tests/fat-write-host", disk, f"fat{bits}", "exercise", "0", "replace")
        discard_cache(disk)
        run("fsck.fat", "-n", disk)
        assert read(disk, "Another parent/Archive 2026/Weekly report 19.txt") == b"replacement payload"
        assert read(disk, "BIG.BIN") == bytes((i * 37) & 255 for i in range(400123))
        assert read(disk, "LOCKED.TXT") == b"anchor"
        print(f"fat{bits} mutation and readback PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mount", type=Path)
    parser.add_argument("--exfat-driver", type=Path, required=True)
    args = parser.parse_args()
    target = args.mount.resolve(strict=True)
    if not target.is_mount() or target == Path("/") or not __debug__:
        parser.error("provide a mounted test volume and enable Python assertions")
    with tempfile.TemporaryDirectory(dir=target, prefix="srvros-media-") as media, \
            tempfile.TemporaryDirectory() as tmp:
        exercise(Path(media), Path(tmp), args.exfat_driver.resolve(strict=True))
