#!/usr/bin/env python3
"""Verify ext4 admission, replay and persistence on a write-enabled QEMU USB device."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from test_ext2 import create
from test_ext4 import clean, debugfs, fragmented
from test_ext4_links import indexed
from test_ext4_fast_dirs import split_image, check_split
from test_ext4_fast_links import moves_image, check_moves
from test_ext4_fast_orphans import combined as fast_orphans
from test_ext4_fast_truncate import replay_image as fast_truncate
from test_ext_orphans import chain, detach
from test_ext_recovery import fast_image
from test_ext4_fast import fixture as fast_operations, verify as verify_operations


def main():
    root = Path(__file__).resolve().parents[1]
    out = root/"build/review/ext4-volume"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-ext4-boot-") as tmp, \
            tempfile.TemporaryDirectory(prefix="srvros-media-", dir=os.getenv("SRVROS_TEST_MEDIA_DIR")) as media:
        archive = Path(tmp)/"initramfs.tar"
        shutil.copyfile(root/"build/iso_root/boot/initramfs.tar", archive)
        with tarfile.open(archive, "a", format=tarfile.USTAR_FORMAT) as bundle:
            bundle.add(root/"build/userspace/test_ext4_links_guest.elf", arcname="./ext4-links")
        iso = build_iso(str(root), tmp, 800, 600, os.environ.copy(), initramfs_path=archive,
                        cmdline="srvros.storage=ram srvros.usb-storage=rw")
        disk, tree = Path(media)/"ext4.img", Path(tmp)/"tree"
        devices = ["-drive", f"if=none,id=card,file={disk},format=raw,cache=writethrough",
                   "-device", "usb-storage,drive=card"]

        def check(cases, log):
            before = hashlib.sha256(disk.read_bytes()).digest()
            run_guest("qemu-system-x86_64", iso, devices, cases, out/log)
            assert hashlib.sha256(disk.read_bytes()).digest() == before

        create(tree, disk, 1024, kind="ext4")
        fragmented(tree, disk, 1024, "metadata_csum,64bit")
        check([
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
        disk.unlink()
        create(Path(tmp)/"writes", disk, 1024, kind="ext4")
        result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                 "flush-cut", "4", "replace", "ext4"])
        assert result.returncode == 78
        check([
            ("mount usb0 /vol", "mount: failed"),
            ("mount ext4 usb0 /vol", "mount: failed"),
            ("df /vol", "df: not mounted"),
        ], "dirty.log")
        print("ext4 guest read-only recovery refusal and unchanged disk PASS", flush=True)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("df /vol", "df: /vol type=ext4 device=usb0 mode=rw"),
            ("cat /vol/data", b"lower\r\n"),
            ("write /vol/Hello changed", "write: /vol/Hello 7 bytes"),
            ("write /vol/nested/new durable", "write: /vol/nested/new 7 bytes"),
            ("sync", "sync: complete"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/nested/link", b"changed\r\n"),
            ("cat /vol/nested/new", b"durable\r\n"),
            ("unmount /vol", b""),
        ], out/"write.log")
        assert "journal=replayed" in (out/"write.log").read_text(errors="replace")
        clean(disk)
        for name, expected in [("/data", b"lower"), ("/Hello", b"changed"), ("/nested/new", b"durable")]:
            assert debugfs(disk, "cat "+name) == expected
        print("ext4 guest replay, writes, remount and external checks PASS", flush=True)

        linked = int(debugfs(disk, "stat /nested/new").split()[1])
        debugfs(disk, "set_inode_field /nested/new size 3", True)
        chain(disk, [detach(disk, "/data"), linked, detach(disk, "/nested/empty")])
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount ext4 usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/Hello", b"changed\r\n"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/nested/new", b"dur\r\n"),
            ("unmount /vol", b""),
        ], out/"orphans.log")
        clean(disk)
        assert not debugfs(disk, "stat /data")
        assert debugfs(disk, "cat /nested/new") == b"dur"
        print("ext4 guest orphan cleanup, truncation and read-only remount PASS", flush=True)

        disk.unlink()
        subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", "1024", "-O", "fast_commit",
                        "-I", "256", "-d", Path(tmp)/"writes", disk, "64M"], check=True)
        result = subprocess.run([root/"build/tests/ext2-write-host", disk,
                                 "flush-cut", "4", "replace", "ext4"])
        assert result.returncode == 78
        disk.write_bytes(fast_image(disk, 1024, "/Hello", 0o604))
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount ext4 usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/data", b"lower\r\n"),
            ("write /vol/new recovered", "write: /vol/new 9 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/new", b"recovered\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-commit.log")
        clean(disk)
        assert b"0604" in debugfs(disk, "stat /nested/link")
        print("ext4 guest full and fast commit replay, writes and remount PASS", flush=True)

        disk.unlink()
        fast_operations(Path(tmp)/"operations", disk, 1024)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/box/moved", b"created\r\n"),
            ("cat /vol/nested/alias", b"hello\r\n"),
            ("write /vol/box/extra durable", "write: /vol/box/extra 7 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/box/extra", b"durable\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-operations.log")
        verify_operations(disk, 1024)
        print("ext4 guest fast commit mappings and directory updates PASS", flush=True)

        disk.unlink()
        verify_orphans, *_ = fast_orphans(Path(tmp)/"combined", disk, 1024)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/new", b"saved\r\n"),
            ("write /vol/hello durable", "write: /vol/hello 7 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/new", b"saved\r\n"),
            ("cat /vol/hello", b"durable\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-orphans.log")
        verify_orphans(disk)
        print("ext4 guest full and fast commits with both orphan trackers PASS", flush=True)

        disk.unlink()
        verify_truncate, *_ = fast_truncate(Path(tmp)/"truncate", disk, 1024)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("ls /vol", "moved 12295 bytes"),
            ("write /vol/hello durable", "write: /vol/hello 7 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("ls /vol", "partial 12295 bytes"),
            ("cat /vol/hello", b"durable\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-truncate.log")
        verify_truncate(disk)
        print("ext4 guest fast commit on a truncating inode PASS", flush=True)

        disk.unlink()
        split_image(Path(tmp)/"split", disk)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/index/recovered", b"hello\r\n"),
            ("write /vol/index/extra durable", "write: /vol/index/extra 7 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/index/extra", b"durable\r\n"),
            ("cat /vol/index/entry", b"indexed\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-split.log")
        check_split(disk)
        print("ext4 guest fast commit root promotion and interior split PASS", flush=True)

        disk.unlink()
        moves_image(Path(tmp)/"moves", disk, 1024)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount usb0 /vol", "mount: failed"),
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("cat /vol/near", b"indexed\r\n"),
            ("cat /vol/far", b"hello\r\n"),
            ("cat /vol/renamed", b"hello\r\n"),
            ("write /vol/lost+found/moved/sub/new saved", "write: /vol/lost+found/moved/sub/new 5 bytes"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/lost+found/moved/sub/new", b"saved\r\n"),
            ("cat /vol/near", b"indexed\r\n"),
            ("cat /vol/far", b"hello\r\n"),
            ("unmount /vol", b""),
        ], out/"fast-moves.log")
        check_moves(disk)
        print("ext4 guest fast commit directory moves and symbolic links PASS", flush=True)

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

        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount -w ext4 usb0 /vol", "type=ext4 mode=rw"),
            ("run /ext4-links append", "volume stream append PASS"),
            ("run /ext4-links write", "ext4 libc mutations PASS"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=ext4 mode=ro"),
            ("cat /vol/stream.bin", b"first second\r\n"),
            ("cat /vol/indir/alias", b"hello\r\n"),
            ("cat /vol/short", "cat: not found"),
            ("unmount /vol", b""),
        ], out/"link-write.log")
        clean(disk)
        assert b"Root node dump" in debugfs(disk, "htree_dump /index")
        assert b"../Hello" in debugfs(disk, "stat /index/alias")
        print("ext4 guest indexed edits, symlink creation, rename and unlink PASS", flush=True)

        disk.unlink()
        with disk.open("xb") as f:
            f.truncate(16*1024*1024)
        subprocess.run(["mkfs.fat", "-F", "16", disk], check=True)
        run_guest("qemu-system-x86_64", iso, devices, [
            ("mount -w fat16 usb0 /vol", "type=fat16 mode=rw"),
            ("run /ext4-links append", "volume stream append PASS"),
            ("unmount /vol", b""),
            ("mount usb0 /vol", "type=fat16 mode=ro"),
            ("cat /vol/stream.bin", b"first second\r\n"),
            ("unmount /vol", b""),
        ], out/"fat-append.log")
        subprocess.run(["fsck.fat", "-n", disk], check=True)
        assert subprocess.check_output(["mtype", "-i", disk, "::stream.bin"]) == b"first second"
        print("fat16 guest stream append and remount PASS", flush=True)

        disk.unlink()
        optical = Path(tmp)/"optical"
        optical.mkdir()
        (optical/"HELLO.TXT").write_bytes(b"optical")
        subprocess.run(["xorriso", "-as", "mkisofs", "-quiet", "-o", disk, optical], check=True)
        check([
            ("mount -w iso9660 usb0 /vol", "mount: failed"),
            ("mount iso9660 usb0 /vol", "type=iso9660 mode=ro"),
            ("cat /vol/HELLO.TXT", b"optical\r\n"),
            ("write /vol/HELLO.TXT refused", "write: failed"),
            ("unmount /vol", b""),
        ], "iso9660.log")
        print("ISO 9660 guest explicit mount, read and unchanged image PASS", flush=True)


if __name__ == "__main__":
    main()
