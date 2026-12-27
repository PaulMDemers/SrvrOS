#!/usr/bin/env python3
"""Boot with an exFAT system and a disposable write-capable ext2 USB disk."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_ext2 import create


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/ext2-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-ext2-boot-") as folder:
        archive = Path(folder)/"initramfs.tar"
        shutil.copyfile(root/"build/iso_root/boot/initramfs.tar", archive)
        with tarfile.open(archive, "a", format=tarfile.USTAR_FORMAT) as bundle:
            with (root/"build/userspace/test_ext2_rename_guest.elf").open("rb") as elf:
                info = tarfile.TarInfo("./ext2-rename")
                info.mode = 0o755
                info.size = os.fstat(elf.fileno()).st_size
                bundle.addfile(info, elf)
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(), initramfs_path=archive,
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        disk = Path(folder)/"ext2.img"
        create(Path(folder)/"tree", disk, 1024)
        # Stop after the commit flush, before any metadata reaches its home.
        result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                 "flush-cut", "2", "replace"])
        assert result.returncode == 78
        before = hashlib.sha256(disk.read_bytes()).digest()
        devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                   "-device", "usb-storage,drive=card"]
        cases = [
            ("mount usb0 /vol", "mount: usb0 on /vol type=ext2 mode=ro"),
            ("cat /vol/data", b"lower\r\n"),
            ("df /vol/Hello", "df: /vol type=ext2 device=usb0 mode=ro"),
            ("cat /vol/Hello", b"hello\r\n"),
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
        assert "journal=pending-read-only" in (out/"ext2.log").read_text(errors="replace")
        print("ext2 guest read-only USB, remount and unchanged disk PASS", flush=True)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount -w ext2 usb0 /vol", "type=ext2 mode=rw"),
            ("cat /vol/data", b"lower\r\n"),
            ("unmount /vol", b""),
        ], out/"ext2-replay.log")
        assert "journal=replayed" in (out/"ext2-replay.log").read_text(errors="replace")
        subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
        assert subprocess.check_output(["debugfs", "-R", "cat /data", disk],
                                       stderr=subprocess.DEVNULL) == b"lower"
        print("ext2 guest committed replacement replay PASS", flush=True)
        disk.unlink()
        create(Path(folder)/"clean", disk, 1024)
        other = Path(folder)/"other.img"
        create(Path(folder)/"second", other, 1024)
        devices += ["-drive", f"if=none,id=second,file={other},format=raw,cache=writethrough",
                    "-device", "usb-storage,drive=second"]
        cases = [
            ("mount -w ext2 usb0 /vol", "type=ext2 mode=rw"),
            ("df /vol", "df: /vol type=ext2 device=usb0 mode=rw"),
            ("write /vol/Hello changed", "write: /vol/Hello 7 bytes"),
            ("cat /vol/nested/link", b"changed\r\n"),
            ("write /vol/nested/New.txt durable", "write: /vol/nested/New.txt 7 bytes"),
            ("run /ext2-rename", "ext2 rename guest PASS"),
            ("mount -w ext2 usb1 /other", "type=ext2 mode=rw"),
            ("run /fat/bin/cp /vol/hello /vol/transfer", "exited status=0"),
            ("run /fat/bin/chmod 600 /vol/transfer", "exited status=0"),
            ("run /fat/bin/mv /vol/transfer /other/private", "exited status=0"),
            ("cat /other/private", b"durable\r\n"),
            ("unmount /other", b""),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext2 mode=ro"),
            ("cat /vol/archive/empty/link", b"changed\r\n"),
            ("cat /vol/hello", b"durable\r\n"),
            ("write /vol/Hello refused", "write: failed"),
            ("fsck /fat", "errors=0 ok"),
            ("unmount /vol", b""),
        ]
        run_guest("qemu-system-x86_64", iso, devices, cases, out/"ext2-write.log")
        subprocess.run(["e2fsck", "-fn", disk], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["e2fsck", "-fn", other], check=True, stdout=subprocess.DEVNULL)
        assert b"transfer" not in subprocess.check_output(["debugfs", "-R", "ls -p /", disk])
        assert re.search(rb"Mode:\s+0600\b", subprocess.check_output(["debugfs", "-R", "stat /private", other]))
        assert subprocess.check_output(["debugfs", "-R", "cat /private", other]) == b"durable"
        print("ext2 cross-volume move retained private access and removed source PASS")
        for path, expected in [("/Hello", b"changed"), ("/archive/empty/link", b"changed"),
                               ("/hello", b"durable")]:
            assert subprocess.check_output(["debugfs", "-R", "cat "+path, disk],
                                           stderr=subprocess.DEVNULL) == expected
        print("ext2 guest writable USB, sync, read-only remount and external checks PASS")


if __name__ == "__main__":
    main()
