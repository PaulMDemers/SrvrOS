#!/usr/bin/env python3
"""Boot with an exFAT system and disposable, write-capable USB FAT media."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_fat import create, run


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

            cases = [
                ("mount -w auto usb0 /vol", "usage: mount"),
                (f"mount -w {kind} usb0 /vol", f"type={kind} mode=rw"),
                ("write /vol/NEW.TXT durable", "write: /vol/NEW.TXT 7 bytes"),
                ("write /vol/NEST/QuarterlyReport.txt saved", "write: /vol/NEST/QuarterlyReport.txt 5 bytes"),
                ("write /vol/DATA.BIN changed", "write: /vol/DATA.BIN 7 bytes"),
                ("sync", "sync: complete"),
                ("unmount /vol", b""),
                ("mount usb0 /vol", f"type={kind} mode=ro"),
                ("cat /vol/NEW.TXT", b"durable\r\n"),
                ("cat /vol/NEST/QuarterlyReport.txt", b"saved\r\n"),
                ("cat /vol/DATA.BIN", b"changed\r\n"),
                ("fsck /fat", "errors=0 ok"),
                ("unmount /vol", b""),
            ]
            run_guest("qemu-system-x86_64", iso, devices, cases, out / f"{kind}-rw.log")
            run("fsck.fat", "-n", disk)
            for name, expected in [("NEW.TXT", b"durable"), ("DATA.BIN", b"changed"),
                                   ("NEST/QuarterlyReport.txt", b"saved")]:
                if subprocess.check_output(["mtype", "-i", disk, "::" + name]) != expected:
                    raise RuntimeError(f"{kind} incorrect contents of {name}")
            print(f"{kind} guest: PASS, writes verified after remount and offline", flush=True)


if __name__ == "__main__":
    main()
