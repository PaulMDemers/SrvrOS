"""Verify the native Air6,2 superblock probe on a disposable sparse filesystem."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from air62_ssd_probe import EXT4, ext4_metadata
from test_ext3_data import crc32c


def exercise(driver):
    with tempfile.TemporaryDirectory() as folder:
        image = Path(folder) / "ubuntu.img"
        with image.open("wb") as f:
            f.truncate(EXT4["blocks"] * EXT4["block_size"])
        subprocess.run(["mkfs.ext4", "-q", "-F", "-E", "nodiscard,lazy_itable_init=1,lazy_journal_init=1",
                        "-b4096", "-I256", "-N7389184", "-O", "metadata_csum_seed,orphan_file", image], check=True)
        with image.open("rb") as f:
            f.seek(1024)
            clean = f.read(1024)
        meta = ext4_metadata(clean)
        rows = subprocess.check_output([driver, image, "ext4-pass"], text=True).splitlines()
        assert rows == [
            f"air62-ssd-ext4: identity={meta['identity']} blocks=29544951 block_size=4096 inodes=7389184 inode_size=256",
            "air62-ssd-groups: blocks_per_group=32768 inodes_per_group=8192 descriptor=64 journal=8 orphan_file=12",
            "air62-ssd-features: compat=4156 incompat=8898 ro_compat=1131 state=1 last_orphan=0",
        ]
        subprocess.run([driver, image, "ext4-fail"], check=True, env=dict(os.environ, SRVROS_FAIL_READ_OFFSET="1024"))
        # Linux may set the first two flags on a mounted volume. The kernel
        # must still refuse either one, even with a correct checksum.
        for offset, mask in [(96, 4), (102, 1), (232, 1), (58, 2), (99, 128), (24, 1),
                             (56, 1), (101, 4), (1020, 1)]:
            changed = bytearray(clean)
            changed[offset] ^= mask
            if offset != 1020:
                struct.pack_into("<I", changed, 1020, crc32c(changed[:1020]))
            with image.open("r+b") as f:
                f.seek(1024)
                f.write(changed)
            subprocess.run([driver, image, "ext4-fail"], check=True, stdout=subprocess.DEVNULL)
            if offset in (96, 102):
                assert ext4_metadata(changed) == meta
            else:
                try:
                    ext4_metadata(changed)
                except ValueError:
                    continue
                raise AssertionError(f"accepted damaged reference at {offset}")
    print("Air6,2 ext4: PASS geometry, flags, checksum, read failure, no mounts or writes")


if __name__ == "__main__":
    exercise(sys.argv[1])
