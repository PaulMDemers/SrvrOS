#!/usr/bin/env python3
"""Boot with an exFAT system and disposable, write-capable USB FAT media."""
import hashlib
import os
from pathlib import Path
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_fat import create


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/fat-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-fat-boot-") as folder:
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        for bits in (12, 16, 32):
            kind = f"fat{bits}"
            disk = Path(folder) / f"{kind}.img"
            create(disk, bits)
            before = hashlib.sha256(disk.read_bytes()).digest()
            devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                       "-device", "usb-storage,drive=card"]
            cases = [
                ("mount usb0 /vol", f"mount: usb0 on /vol type={kind} mode=ro"),
                ("df /vol/DATA.BIN", f"df: /vol type={kind} device=usb0 mode=ro"),
                ("cat /vol/NEST/Long File Name.txt", b"nested\r\n"),
                ("write /vol/DATA.BIN refuse", "write: failed"),
                ("write /vol/NEW.TXT refuse", "write: failed"),
                ("fsck /fat", "errors=0 ok"),
                ("sync", "sync: complete"),
                ("unmount /vol", b""),
                ("df /vol", "df: not mounted"),
                (f"mount {kind} usb0 /vol", f"type={kind} mode=ro"),
                ("cat /vol/NEST/Long File Name.txt", b"nested\r\n"),
            ]
            run_guest("qemu-system-x86_64", iso, devices, cases, out / f"{kind}.log")
            if hashlib.sha256(disk.read_bytes()).digest() != before:
                raise RuntimeError(f"{kind} media changed")
            print(f"{kind} guest: PASS, USB image unchanged", flush=True)


if __name__ == "__main__":
    main()
