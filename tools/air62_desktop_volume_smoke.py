#!/usr/bin/env python3
"""Exercise the real Files-to-Text session on disposable USB ext4 in QEMU.

This checks the desktop independent of the Air's guarded native AHCI path.
"""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP

from displayd_resolution_smoke import build_iso, choose_port, connect_serial, read_until


def main():
    root = Path(__file__).resolve().parents[1]
    build = root / "build"
    log = build / "review/air62-desktop-volume.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="air62-volume-") as tmp:
        tree = Path(tmp) / "tree"
        share = tree / "usr/share"
        docs = share / "doc"
        docs.mkdir(parents=True)
        for i in range(300):
            (docs / f"entry-{i:03}").mkdir()
        licenses = share / "common-licenses"
        licenses.mkdir()
        (licenses / "LGPL-3").write_text("Read-only linked document.\n" * 240)
        (licenses / "LGPL").symlink_to("LGPL-3")
        disk = Path(tmp) / "volume.img"
        subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", "4096", "-d", tree,
                        disk, "32M"], check=True)
        before = hashlib.sha256(disk.read_bytes()).digest()
        iso = build_iso(str(root), tmp, 1280, 800, os.environ.copy(),
                        kernel_path=build / "kernel/srvros.elf",
                        initramfs_path=build / "air62-ssd-image/initramfs.tar",
                        cmdline="srvros.storage=ram")
        port = choose_port(38001, 42000)
        command = ["qemu-system-x86_64", "-M", "q35", "-m", "768", "-cdrom", iso,
                   "-boot", "d", "-display", "none", "-monitor", "none", "-nic", "none",
                   "-qmp", f"unix:{tmp}/qmp,server=on,wait=off",
                   "-no-reboot", "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on",
                   "-device", "qemu-xhci", "-device", "usb-kbd",
                   "-drive", f"if=none,id=card,file={disk},format=raw,readonly=on",
                   "-device", "usb-storage,drive=card"]
        with log.open("wb") as out:
            process = subprocess.Popen(command)
            try:
                with connect_serial(port, 15) as serial:
                    serial.settimeout(.2)

                    def expect(marker, seconds=45):
                        data = read_until(serial, marker, seconds)
                        out.write(data)
                        out.flush()
                        if marker not in data:
                            raise RuntimeError(f"Missing {marker!r}, see {log}")
                        return data

                    expect(b"srv> ")
                    serial.sendall(b"mount ext4 usb0 /ssd\n")
                    expect(b"type=ext4 mode=ro")
                    # Exercise the attended session twice on the same mount.
                    qmp = QMP(Path(tmp) / "qmp")
                    try:
                        for _ in range(2):
                            serial.sendall(b"run /fat/bin/deskd --apps\n")
                            expect(b"desktools: files-location path=/ssd history=")
                            time.sleep(1)
                            for key in ("f10", "end", "ret"):
                                qmp.call("human-monitor-command", {"command-line": f"sendkey {key}"})
                                time.sleep(.3)
                            result = expect(b"\nsrv> ")
                            if b"deskd: exited" not in result or b"deskd: FAIL" in result:
                                raise RuntimeError(f"Desktop failed to exit, see {log}")
                    finally:
                        qmp.stream.close()
                        qmp.sock.close()
                    serial.sendall(b"run /fat/bin/deskd --ssd-places\n")
                    data = expect(b"desktop-ssd: result=PASS reaped=2 errors=0", 150)
                    for marker in (b"path=/ssd/usr/share/doc", b"offset=256", b"path=/ssd/usr/share/common-licenses"):
                        if marker not in data:
                            raise RuntimeError(f"Missing {marker!r}, see {log}")
                    if b"srv> " not in data.split(b"desktop-ssd: result=PASS")[-1]:
                        expect(b"srv> ")
                    serial.sendall(b"unmount /ssd\n")
                    expect(b"\nsrv> ")
                    serial.sendall(b"df /ssd\n")
                    expect(b"df: not mounted")
            finally:
                process.terminate()
                process.wait(timeout=10)
        if hashlib.sha256(disk.read_bytes()).digest() != before:
            raise RuntimeError("Disposable ext4 volume changed")
        print("PASS two ordinary desktop opens and exits, Files Places, paging, linked document in Text, application exit and unchanged ext4")


if __name__ == "__main__":
    main()
