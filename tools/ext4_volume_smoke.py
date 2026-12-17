#!/usr/bin/env python3
"""Verify ext4 read-only admission on a write-enabled QEMU USB device."""
import hashlib
import os
from pathlib import Path
import shutil
import struct
import tarfile
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_ext2 import create
from test_ext3_data import crc32c
from test_ext4 import clean, fragmented
from test_ext4_links import indexed


def main():
    root = Path(__file__).resolve().parents[1]
    out = root/"build/review/ext4-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-ext4-boot-") as tmp:
        archive = Path(tmp)/"initramfs.tar"
        shutil.copyfile(root/"build/iso_root/boot/initramfs.tar", archive)
        with tarfile.open(archive, "a", format=tarfile.USTAR_FORMAT) as bundle:
            bundle.add(root/"build/userspace/test_ext4_links_guest.elf", arcname="./ext4-links")
        iso = build_iso(str(root), tmp, 800, 600, os.environ.copy(), initramfs_path=archive,
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        disk, tree = Path(tmp)/"ext4.img", Path(tmp)/"tree"
        devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                   "-device", "usb-storage,drive=card"]

        def check(cases, log):
            before = hashlib.sha256(disk.read_bytes()).digest()
            run_guest("qemu-system-x86_64", iso, devices, cases, out/log)
            assert hashlib.sha256(disk.read_bytes()).digest() == before

        create(tree, disk, 1024, kind="ext4")
        fragmented(tree, disk, 1024, "metadata_csum,64bit")
        check([
            ("mount -w ext4 usb0 /vol", "mount: failed"),
            ("mount ext3 usb0 /vol", "mount: failed"),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("df /vol/Hello", "df: /vol type=ext4 device=usb0 mode=ro"),
            ("cat /vol/Hello", b"hello\r\n"),
            ("cat /vol/hello", b"lower\r\n"),
            ("write /vol/Hello refused", "write: failed"),
            ("write /vol/new refused", "write: failed"),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("mount ext4 usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/nested/link", b"hello\r\n"),
            ("unmount /vol", b""),
            ("fsck /fat", "errors=0 ok"),
        ], "clean.log")
        clean(disk)
        print("ext4 guest USB reads, write refusal, remount and unchanged disk PASS", flush=True)
        with disk.open("r+b") as f:
            f.seek(1024)
            sb = bytearray(f.read(1024))
            sb[96] |= 4
            struct.pack_into("<I", sb, 1020, crc32c(sb[:1020]))
            f.seek(1024)
            f.write(sb)
        check([
            ("mount usb0 /vol", "mount: failed"),
            ("mount ext4 usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "mount: failed"),
            ("df /vol", "df: not mounted"),
        ], "dirty.log")
        print("ext4 guest recovery refusal and unchanged disk PASS", flush=True)

        disk.unlink()
        indexed(Path(tmp)/"indexed", disk, 1024, names=36)
        check([
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("run /ext4-links", "ext4 libc links PASS"),
            ("cat /vol/short", b"hello\r\n"),
            ("cat /vol/long", b"hello\r\n"),
            ("cat /vol/absolute", b"indexed\r\n"),
            ("cat /vol/indir/up", b"hello\r\n"),
            ("ls /vol/indir", "entry 7 bytes"),
            ("cat /vol/loop", "cat: not found"),
            ("cat /vol/escape", "cat: not found"),
            ("write /vol/short refused", "write: failed"),
            ("unmount /vol", b""),
            ("mount ext4 usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/indir/entry", b"indexed\r\n"),
            ("unmount /vol", b""),
        ], "links.log")
        clean(disk)
        print("ext4 guest HTree, symlinks, write refusal and unchanged disk PASS", flush=True)


if __name__ == "__main__":
    main()
