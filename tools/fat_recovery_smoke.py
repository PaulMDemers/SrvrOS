#!/usr/bin/env python3
"""Boot SrvrOS against disposable FAT images cut immediately after commit."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_fat import run
from test_fat_recovery import fixture, locator


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--driver", default="build/tests/fat-recovery-host")
    parser.add_argument("--ordinary", action="store_true", help="use unmodified mkfs.fat volumes")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/fat-recovery"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-fat-recovery-") as folder:
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        for bits in (12, 16, 32):
            kind = f"fat{bits}"
            disk = Path(folder) / f"{kind}.img"
            fixture(disk, bits, args.ordinary)
            marker = locator(disk)
            cut = subprocess.run([args.driver, disk, kind, "txn", "replace", "flush-cut", "2"])
            assert cut.returncode == 78
            target = "NEST/Existing target.txt"
            assert subprocess.check_output(["mtype", "-i", disk, "::"+target]) == b"old"
            before = hashlib.sha256(disk.read_bytes()).digest()
            devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                       "-device", "usb-storage,drive=card"]
            read = ("cat /vol/"+target, b"source contents\r\n")
            unmount = ("unmount /vol", b"")
            mount = ("mount usb0 /vol", f"type={kind} mode=ro")
            run_guest("qemu-system-x86_64", iso, devices, [mount, read, unmount], out / f"{kind}-ro.log")
            assert hashlib.sha256(disk.read_bytes()).digest() == before
            print(kind, "read-only recovery view and unchanged disk PASS", flush=True)
            cases = [(f"mount -w {kind} usb0 /vol", f"type={kind} mode=rw"), read,
                     ("write /vol/NEXT.TXT durable", "write: /vol/NEXT.TXT 7 bytes"),
                     ("sync", "sync: complete"), unmount, mount, read,
                     ("cat /vol/NEXT.TXT", b"durable\r\n"), ("fsck /fat", "errors=0 ok"), unmount]
            run_guest("qemu-system-x86_64", iso, devices, cases, out / f"{kind}-rw.log")
            run("fsck.fat", "-n", disk)
            for name, data in [(target, b"source contents"), ("NEXT.TXT", b"durable"), ("ANCHOR.TXT", b"anchor")]:
                assert subprocess.check_output(["mtype", "-i", disk, "::"+name]) == data
            assert not any(disk.read_bytes()[marker:marker+512])
            print(kind, "replay, subsequent write, remount and external checks PASS", flush=True)


if __name__ == "__main__":
    main()
