#!/usr/bin/env python3
"""Boot with an exFAT system and a disposable write-capable ext2 USB disk."""
import hashlib
import os
from pathlib import Path
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_ext2 import create


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/ext2-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-ext2-boot-") as folder:
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        disk = Path(folder)/"ext2.img"
        create(Path(folder)/"tree", disk, 1024)
        before = hashlib.sha256(disk.read_bytes()).digest()
        devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                   "-device", "usb-storage,drive=card"]
        cases = [
            ("mount -w ext2 usb0 /vol", "mount: failed"),
            ("mount usb0 /vol", "mount: usb0 on /vol type=ext2 mode=ro"),
            ("df /vol/Hello", "df: /vol type=ext2 device=usb0 mode=ro"),
            ("cat /vol/Hello", b"hello\r\n"),
            ("cat /vol/hello", b"lower\r\n"),
            ("write /vol/Hello refuse", "write: failed"),
            ("write /vol/new refuse", "write: failed"),
            ("fsck /fat", "errors=0 ok"),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("df /vol", "df: not mounted"),
            ("mount ext2 usb0 /vol", "type=ext2 mode=ro"),
            ("cat /vol/nested/link", b"hello\r\n"),
            ("unmount /vol", b""),
        ]
        run_guest("qemu-system-x86_64", iso, devices, cases, out/"ext2.log")
        assert hashlib.sha256(disk.read_bytes()).digest() == before
        print("ext2 guest read-only USB, remount and unchanged disk PASS")


if __name__ == "__main__":
    main()
