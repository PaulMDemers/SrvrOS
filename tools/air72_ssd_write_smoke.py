"""Exercise Air7,2 Ubuntu ext4 writes on a disposable, writable sparse disk."""
import errno
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_ext3_data import crc32c
from air72_ssd_smoke import ROOT, BUILD, LENGTH, START, build_iso, fixture, trial

BASE = START * 512


def partition(disk, path):
    """Extract the ext4 partition without materializing its holes."""
    end = BASE + LENGTH * 512
    with disk.open("rb", buffering=0) as src, path.open("wb") as out:
        out.truncate(end - BASE)
        pos = BASE
        while pos < end:
            try:
                start = src.seek(pos, os.SEEK_DATA)
            except OSError as exc:
                if exc.errno != errno.ENXIO:
                    raise
                break
            if start >= end:
                break
            pos = min(src.seek(start, os.SEEK_HOLE), end)
            src.seek(start)
            out.seek(start - BASE)
            while src.tell() < pos:
                out.write(src.read(min(1 << 20, pos - src.tell())))


def debug(path, command):
    return subprocess.check_output(["debugfs", "-R", command, path], text=True)


def set_fields(disk, ubuntu, path, **fields):
    """Copy only the edited inode block back to the disposable disk."""
    for field, value in fields.items():
        subprocess.run(["debugfs", "-w", "-R", f"set_inode_field {path} {field} {value}", ubuntu], check=True)
    block = int(re.search(r"located at block (\d+)", debug(ubuntu, f"imap {path}"))[1])
    with disk.open("r+b") as raw, ubuntu.open("rb") as volume:
        volume.seek(block * 4096)
        raw.seek(BASE + block * 4096)
        raw.write(volume.read(4096))


def check_attributes(ubuntu, path, uid, gid, mode):
    stat = debug(ubuntu, f"stat {path}")
    owner = re.search(r"User:\s+(\d+)\s+Group:\s+(\d+)", stat)
    access = re.search(r"Mode:\s+([0-7]+)", stat)
    if not owner or not access or (int(owner[1]), int(owner[2]), int(access[1], 8)) != (uid, gid, mode):
        raise RuntimeError(f"Expected {uid}:{gid} mode {mode:04o} on {path}, got {stat}")
    return int(re.search(r"Inode:\s+(\d+)", stat)[1])


def protected(disk):
    # The only admitted window is the Linux partition.
    with disk.open("rb") as f:
        sha = hashlib.sha256()
        remaining = BASE
        while remaining:
            chunk = f.read(min(4 << 20, remaining))
            if not chunk:
                raise RuntimeError("short disk image")
            sha.update(chunk)
            remaining -= len(chunk)
        f.seek(BASE + LENGTH * 512)
        sha.update(f.read())
        return sha.digest()


def main(home=False):
    with tempfile.TemporaryDirectory(prefix="air72-write-") as tmp:
        tmp = Path(tmp)
        disk = fixture(tmp, data=True)
        if home:
            from air72_ssd_home_smoke import trial as home_trial
            root = tmp / "home"
            root.mkdir()
            home_trial(root, disk, True, data=True)
            return
        iso = build_iso(str(ROOT), str(tmp), 1280, 800, os.environ.copy(),
                        kernel_path=BUILD / "air72-ssd-vm/srvros.elf", immediate=True,
                        cmdline="srvros.log=debug srvros.storage=ram")
        ubuntu = tmp / "ubuntu"
        partition(disk, ubuntu)
        path = "/home/paul/existing.txt"
        set_fields(disk, ubuntu, path, uid=1001, gid=1002)
        original = check_attributes(ubuntu, path, 1001, 1002, 0o600)
        before = protected(disk)
        for case, value in (("create", "first-boot"), ("overwrite", "second-boot")):
            trial(tmp, iso, disk, case, b"mounted /internal type=ext4 mode=rw", data=True, mutate=True)
            partition(disk, ubuntu)
            subprocess.run(["e2fsck", "-fn", ubuntu], check=True)
            for name, content in (("home/paul/proof.txt", value), ("home/paul/existing.txt", "updated"),
                                  ("usr/share/note.txt", "second-location"),
                                  ("hard-link", "Read-only linked document.\n" * 240)):
                if debug(ubuntu, f"cat /{name}") != content:
                    raise RuntimeError(f"{case} persisted bytes mismatch in {name}")
            if check_attributes(ubuntu, path, 1001, 1002, 0o600) != original:
                raise RuntimeError("Editing replaced the original inode")
            copied = check_attributes(ubuntu, "/home/paul/plain", 0, 0, 0o600)
            moved = check_attributes(ubuntu, "/home/paul/renamed", 1001, 1002, 0o600)
            if len({original, copied, moved}) != 3:
                raise RuntimeError("Copies share an inode")
            if case == "create":
                renamed = moved
            elif renamed != moved:
                raise RuntimeError("Ordinary overwrite replaced the preserved destination")
            for name, expected in (("plain", "updated"), ("renamed", "updated" if case == "create" else "script"),
                                   ("archive/script", "script")):
                if debug(ubuntu, f"cat /home/paul/{name}") != expected:
                    raise RuntimeError(f"Wrong {name} contents")
            check_attributes(ubuntu, "/home/paul/archive", os.getuid(), os.getgid(), 0o700)
            check_attributes(ubuntu, "/home/paul/archive/script", os.getuid(), os.getgid(), 0o751)
            if protected(disk) != before:
                raise RuntimeError("write outside Ubuntu")
            print(f"PASS {case} clean Ubuntu, verified contents and Unix metadata, unchanged EFI and GPT", flush=True)
        # Mark recovery required with a valid superblock checksum.
        with disk.open("r+b", buffering=0) as raw:
            raw.seek(BASE + 1024)
            clean = raw.read(1024)
            dirty = bytearray(clean)
            dirty[96] |= 4
            struct.pack_into("<I", dirty, 1020, crc32c(dirty[:1020]))
            raw.seek(BASE + 1024)
            raw.write(dirty)
            trial(tmp, iso, disk, "rw-dirty", b"ext4 refused", data=True)
            raw.seek(BASE + 1024)
            raw.write(clean)
        # debugfs updates the inode checksum. Only the link count is wrong.
        set_fields(disk, ubuntu, path, links_count=2)
        trial(tmp, iso, disk, "rw-ownership", b"ext4 refused", data=True)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("--home", action="store_true")
    main(parser.parse_args().home)
