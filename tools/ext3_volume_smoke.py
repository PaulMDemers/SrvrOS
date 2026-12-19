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
from test_ext3_revokes import enable_revokes
from test_ext3_data import configure
from test_ext3_large import pattern
from test_ext3_metadata import volume as metadata_volume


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
        result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                 "flush-cut", "4", "replace", "ext3"])
        assert result.returncode == 78
        check([
            ("mount usb0 /vol", "mount: failed"),
            ("mount ext3 usb0 /vol", "mount: failed"),
            ("df /vol", "df: not mounted"),
        ], "recovery.log")
        print("ext3 guest read-only recovery refusal and unchanged disk PASS", flush=True)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount -w ext3 usb0 /vol", "type=ext3 mode=rw"),
            ("df /vol", "df: /vol type=ext3 device=usb0 mode=rw"),
            ("cat /vol/data", b"lower\r\n"),
            ("write /vol/Hello changed", "write: /vol/Hello 7 bytes"),
            ("write /vol/nested/new durable", "write: /vol/nested/new 7 bytes"),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext3 mode=ro"),
            ("cat /vol/nested/link", b"changed\r\n"),
            ("cat /vol/nested/new", b"durable\r\n"),
            ("unmount /vol", b""),
            ("fsck /fat", "errors=0 ok"),
        ], out/"write.log")
        assert "journal=replayed" in (out/"write.log").read_text(errors="replace")
        subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
        for path, expected in [("/data", b"lower"), ("/Hello", b"changed"), ("/nested/new", b"durable")]:
            assert subprocess.check_output(["debugfs", "-R", "cat "+path, disk],
                                           stderr=subprocess.DEVNULL) == expected
        print("ext3 guest replay, writes, remount and external checks PASS", flush=True)

        for case in ("revokes", "data"):
            disk.unlink()
            create(Path(folder)/case, disk, 1024, kind="ext3")
            if case == "data":
                configure(disk, 1024, 3, revoke=True)
            else:
                enable_revokes(disk, 1024)
            result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                     "flush-cut", "19", "batch", "ext3"])
            assert result.returncode == 78
            run_guest("qemu-system-x86_64", iso, devices, [
                ("mount usb0 /vol", "mount: failed"),
                ("mount -w ext3 usb0 /vol", "type=ext3 mode=rw"),
                ("cat /vol/reused", b"replacement payload\r\n"),
                ("cat /vol/data", b"lower\r\n"),
                ("write /vol/Hello first", "write: /vol/Hello 5 bytes"),
                ("write /vol/Hello final", "write: /vol/Hello 5 bytes"),
                ("cat /vol/nested/link", b"final\r\n"),
                ("unmount /vol", b""),
                ("mount usb0 /vol", "type=ext3 mode=ro"),
                ("cat /vol/nested/link", b"final\r\n"),
                ("unmount /vol", b""),
            ], out/f"{case}.log")
            assert "journal=replayed" in (out/f"{case}.log").read_text(errors="replace")
            subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
            print(f"ext3 guest {case} replay, revoked directory reuse and checkpoint PASS", flush=True)

        for barrier in (11, 18):
            disk.unlink()
            create(Path(folder)/f"large-{barrier}", disk, 1024, kind="ext3")
            configure(disk, 1024, 3, revoke=True)
            length = 64*1024+1
            result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                     "flush-cut", str(barrier), "large-hard", "ext3", str(length)])
            assert result.returncode == 78
            log = out/f"large-{barrier}.log"
            run_guest("qemu-system-x86_64", iso, devices, [
                ("mount usb0 /vol", "mount: failed"),
                ("mount -w ext3 usb0 /vol", "type=ext3 mode=rw"),
                ("write /vol/hello resumed", "write: /vol/hello 7 bytes"),
                ("unmount /vol", b""),
                ("mount usb0 /vol", "type=ext3 mode=ro"),
                ("cat /vol/hello", b"resumed\r\n"),
                ("unmount /vol", b""),
            ], log)
            assert "journal=replayed" in log.read_text(errors="replace")
            subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
            expected = b"hello" if barrier == 11 else pattern(length)
            for path in ("/Hello", "/nested/link"):
                assert subprocess.check_output(["debugfs", "-R", "cat "+path, disk],
                                               stderr=subprocess.DEVNULL) == expected
            print(f"ext3 guest large write recovery at barrier {barrier} PASS", flush=True)

        for barrier in (3, 4):
            disk.unlink()
            metadata_volume(Path(folder)/f"metadata-{barrier}", disk, 1024, 3)
            result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                     "flush-cut", str(barrier), "replace", "ext3"])
            assert result.returncode == 78
            log = out/f"metadata-{barrier}.log"
            # Before commit the guest itself must retire the large /data
            # map. After commit, recovery has already retired those blocks.
            source = "/vol/hello" if barrier == 3 else "/vol/data"
            run_guest("qemu-system-x86_64", iso, devices, [
                ("mount usb0 /vol", "mount: failed"),
                ("mount -w ext3 usb0 /vol", "type=ext3 mode=rw"),
                ("cat "+source, b"lower\r\n"),
                ("write /vol/data updated", "write: /vol/data 7 bytes"),
                ("unmount /vol", b""),
                ("mount usb0 /vol", "type=ext3 mode=ro"),
                ("cat /vol/data", b"updated\r\n"),
                ("unmount /vol", b""),
            ], log)
            assert "journal=replayed" in log.read_text(errors="replace")
            subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
            print(f"ext3 guest multi-descriptor metadata recovery at barrier {barrier} PASS", flush=True)


if __name__ == "__main__":
    main()
