#!/usr/bin/env python3
"""Exercise clean and recovery-required ext3 media on a writable USB transport."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_ext2 import create


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/ext3-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-ext3-boot-") as folder:
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        disk = Path(folder)/"ext3.img"
        create(Path(folder)/"tree", disk, 1024, kind="ext3")
        devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                   "-device", "usb-storage,drive=card"]

        def check(cases, log):
            before = hashlib.sha256(disk.read_bytes()).digest()
            run_guest("qemu-system-x86_64", iso, devices, cases, out/log)
            assert hashlib.sha256(disk.read_bytes()).digest() == before

        check([
            ("mount -w ext3 usb0 /vol", "mount: failed"),
            ("mount -w ext2 usb0 /vol", "mount: failed"),
            ("mount usb0 /vol", "type=ext3 mode=ro"),
            ("df /vol/Hello", "df: /vol type=ext3 device=usb0 mode=ro"),
            ("cat /vol/Hello", b"hello\r\n"),
            ("cat /vol/hello", b"lower\r\n"),
            ("write /vol/Hello refused", "write: failed"),
            ("write /vol/new refused", "write: failed"),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("mount ext3 usb0 /vol", "type=ext3 mode=ro"),
            ("cat /vol/nested/link", b"hello\r\n"),
            ("unmount /vol", b""),
            ("fsck /fat", "errors=0 ok"),
        ], "clean.log")
        subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
        print("ext3 guest read-only USB, remount and unchanged disk PASS", flush=True)
        with disk.open("r+b") as f:
            f.seek(1024+96)
            f.write(b"\x06")  # FILETYPE | RECOVER
        check([
            ("mount usb0 /vol", "mount: failed"),
            ("mount ext3 usb0 /vol", "mount: failed"),
            ("df /vol", "df: not mounted"),
        ], "recovery.log")
        print("ext3 guest recovery refusal and unchanged disk PASS")


if __name__ == "__main__":
    main()
