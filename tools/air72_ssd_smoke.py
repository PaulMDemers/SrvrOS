"""Boot a private sparse replica of the Air7,2 disk geometry on Q35."""
import errno
import hashlib
import os
import re
from pathlib import Path
import struct
import subprocess
import tempfile
import time
import uuid
import zlib

from desktop_foundation_smoke import QMP
from test_ext3_data import crc32c
from displayd_resolution_smoke import build_iso, choose_port, connect_serial, read_until

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SECTORS = 490234752
START = 2203648
LENGTH = 488028160
FS_UUID = "72827282-7282-4282-8282-728272827282"


def fixture(tmp, *, reference=False, data=False, trial_marker=None, conflict=False, files_token=None, permissions=False, text=False):
    disk = tmp / "air.raw"
    tree = tmp / "tree"
    docs = tree / "usr/share/doc"
    docs.mkdir(parents=True)
    for i in range(300):
        (docs / f"entry-{i:03}").mkdir()
    licenses = docs.parent / "common-licenses"
    licenses.mkdir()
    if reference:
        for name in ("GPL-3", "LGPL-3"):
            (licenses / name).write_bytes((Path("/usr/share/common-licenses") / name).read_bytes())
    else:
        (licenses / "LGPL-3").write_text("Read-only linked document.\n" * 240)
    # The lazy desktop view deliberately hides non-public entries. Keep
    # the fixture independent of the builder's umask inside the private tmpdir.
    for entry in tree.rglob("*"):
        entry.chmod(0o755 if entry.is_dir() else 0o644)
    (licenses / "LGPL").symlink_to("LGPL-3")
    if data:
        home = tree / "home/paul"
        home.mkdir(parents=True, mode=0o700)
        (home / "existing.txt").write_text("from-linux")
        (home / "existing.txt").chmod(0o600)
        package = home / "package"
        package.mkdir()
        package.chmod(0o700)
        (package / "script").write_text("script")
        (package / "script").chmod(0o751)
        os.link(licenses / "LGPL-3", tree / "hard-link")
        os.mkfifo(home / "pipe")
        with (home / "large").open("xb") as f:
            f.seek(5 << 30)
            f.write(b"keep")
        for i in range(4300):
            (docs / f"file-{i:04}").touch()
    if files_token:
        trial = home / f"srvros-files-{files_token}"
        trial.mkdir(mode=0o700)
        source = trial / ("text.txt" if text else "source.txt")
        app = "Text" if text else "Files"
        source.write_text(f"SrvrOS {app} trial {files_token}\n")
        source.chmod(0o600)
        if permissions:
            executable = trial / "z-mode.txt"
            executable.write_text(f"#!/bin/false\n# {files_token}\n")
            executable.chmod(0o751)
        if conflict:
            (trial / "verified.txt").write_text("must survive")
    if trial_marker:
        trial = home / f"srvros-ssd-{trial_marker}"
        trial.mkdir(mode=0o700)
        (trial / "allow.txt").write_text(trial_marker)
        if conflict:
            (trial / "proof.txt").write_text("must survive")
    with disk.open("xb") as f:
        f.truncate(SECTORS * 512)
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", "4096", "-g", "32768",
                    "-I", "256", "-U", FS_UUID, "-d", tree, "-E",
                    f"offset={START * 512},lazy_itable_init=1,lazy_journal_init=1,nodiscard",
                    disk, str(LENGTH // 8)], check=True)

    mbr = bytearray(512)
    mbr[450] = 0xee
    struct.pack_into("<II", mbr, 454, 1, SECTORS - 1)
    mbr[510:] = b"\x55\xaa"
    table = bytearray(128 * 128)
    for index, (kind, start, end) in enumerate([
        ("c12a7328-f81f-11d2-ba4b-00a0c93ec93b", 2048, START - 1),
        ("0fc63daf-8483-4772-8e79-3d69d8477de4", START, START + LENGTH - 1)
    ]):
        struct.pack_into("<16s16sQQ", table, index * 128, uuid.UUID(kind).bytes_le,
                         uuid.uuid4().bytes_le, start, end)
    guid = uuid.uuid4().bytes_le
    with disk.open("r+b") as f:
        f.write(mbr)
        for here, other, entries in [(1, SECTORS - 1, 2), (SECTORS - 1, 1, SECTORS - 33)]:
            header = bytearray(struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 65536, 92, 0, 0,
                                           here, other, 34, SECTORS - 34, guid, entries,
                                           128, 128, zlib.crc32(table)))
            struct.pack_into("<I", header, 16, zlib.crc32(header))
            f.seek(here * 512)
            f.write(header)
            f.seek(entries * 512)
            f.write(table)
    return disk


def digest(disk):
    """Hash allocated extents, their positions and the logical file length."""
    size = disk.stat().st_size
    sha = hashlib.sha256(struct.pack("<Q", size))
    pos = 0
    with disk.open("rb", buffering=0) as f:
        while pos < size:
            try:
                start = f.seek(pos, os.SEEK_DATA)
            except OSError as exc:
                if exc.errno != errno.ENXIO:
                    raise
                break
            pos = f.seek(start, os.SEEK_HOLE)
            sha.update(struct.pack("<QQ", start, pos))
            f.seek(start)
            while f.tell() < pos:
                sha.update(f.read(min(1 << 20, pos - f.tell())))
    return sha.digest()


def trial(tmp, iso, disk, case, expected, *, data=False, mutate=False):
    log = BUILD / "review" / f"air72-ssd-{case}.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    before = digest(disk)
    qmp_path = tmp / f"{case}.sock"
    port = choose_port(38001, 42000)
    model = "OTHER SSD" if case == "model" else "APPLE SSD SM0256G"
    # Deliberately writable disposable image. Check actual device I/O and content.
    command = ["qemu-system-x86_64", "-M", "q35", "-m", "2048", "-cdrom", iso,
               "-boot", "d", "-display", "none", "-monitor", "none", "-nic", "none",
               "-qmp", f"unix:{qmp_path},server=on,wait=off", "-no-reboot", "-no-shutdown",
               "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on",
               "-device", "qemu-xhci", "-device", "usb-kbd",
               "-drive", f"if=none,id=ssd,file={disk},format=raw",
               "-device", f"ide-hd,drive=ssd,bus=ide.0,model={model},logical_block_size=512,physical_block_size=4096"]
    with log.open("wb") as out:
        process = subprocess.Popen(command)
        try:
            with connect_serial(port, 15) as serial:
                serial.settimeout(.2)

                def check(command, *markers, prompt=b"\nsrv> ", timeout=60):
                    if command:
                        serial.sendall(command.encode() + b"\n")
                    data = read_until(serial, prompt, timeout)
                    out.write(data)
                    out.flush()
                    for marker in (*markers, prompt):
                        if marker not in data:
                            raise RuntimeError(f"{case} missing {marker!r}, see {log}")

                check("")
                qmp = QMP(qmp_path)
                try:
                    def stats():
                        return next(d["stats"] for d in qmp.call("query-blockstats") if d["device"] == "ssd")

                    baseline = stats()
                    if data:
                        check("ssd mount rw", expected, timeout=150)
                        if mutate:
                            check("ssd mount", b"restart before changing mount mode")
                            check("unmount /internal", b"Use ssd close")
                            check("write /internal/home/paul/pipe forbidden", b"write: failed")
                            check("write /internal/home/paul/large forbidden", b"write: failed")
                            check("write /internal/hard-link forbidden", b"write: failed")
                            home = "/internal/home/paul"
                            if case == "create":
                                check("cat /internal/home/paul/existing.txt", b"from-linux")
                                check("write /internal/home/paul/existing.txt updated", b"write: /internal/")
                                check("write /internal/usr/share/note.txt second-location", b"write: /internal/")
                                for cmd in (f"cp {home}/existing.txt {home}/plain",
                                            f"cp -p {home}/existing.txt {home}/preserved",
                                            f"mv {home}/preserved {home}/renamed",
                                            f"cp -a {home}/package {home}/archive"):
                                    check(f"run /fat/bin/{cmd}", b"exited status=0")
                            if case == "overwrite":
                                check(f"run /fat/bin/cp {home}/package/script {home}/renamed", b"exited status=0")
                                check("cat /internal/home/paul/existing.txt", b"updated")
                                check("cat /internal/usr/share/note.txt", b"second-location")
                                check("cat /internal/home/paul/proof.txt", b"first-boot")
                            value = "first-boot" if case == "create" else "second-boot"
                            check(f"write /internal/home/paul/proof.txt {value}", b"write: /internal/home/paul/proof.txt")
                            check("sync", b"sync: complete")
                            check("cat /internal/home/paul/proof.txt", value.encode())
                            if case == "overwrite":
                                check("ssd close", b"air72-ssd: stopped")
                        else:
                            check("df /internal", b"df: not mounted")
                    elif case == "close":
                        check("desktop ssd", expected, prompt=b"desktools: files-location path=/ssd history=")
                        time.sleep(1)
                        for key in ("f10", "end", "ret"):
                            qmp.call("human-monitor-command", {"command-line": f"sendkey {key}"})
                            time.sleep(.3)
                        check("", b"deskd: exited")
                    else:
                        check("ssd mount", expected, timeout=150)
                    if case in ("browse", "close"):
                        check("ssd health", b"air72-ssd-smart: snapshot=mount status=")
                        check("cat /ssd/usr/share/common-licenses/LGPL", b"Read-only linked document.")
                        check("write /ssd/usr/share/common-licenses/LGPL-3 blocked", b"write: failed")
                        check("unmount /ssd", b"Use ssd close")
                        if case == "browse":
                            check("run /fat/bin/deskd --ssd-places", b"path=/ssd/usr/share/doc",
                                  b"offset=256", b"path=/ssd/usr/share/common-licenses",
                                  b"desktop-ssd: result=PASS reaped=2 errors=0", timeout=150)
                        else:
                            check("ssd close", b"air72-ssd: stopped")
                            check("ssd mount", b"air72-ssd: unavailable")
                    if not data and case != "browse":
                        check("df /ssd", b"df: not mounted")
                    if case in ("browse", "create"):
                        check("reboot", prompt=b"air72-ssd: stopped")
                        deadline = time.monotonic() + 20
                        while qmp.call("query-status")["status"] != "shutdown":
                            if time.monotonic() > deadline:
                                raise RuntimeError("Guest reboot failed")
                            time.sleep(.1)
                    final = stats()
                    for key in ("wr_operations", "wr_bytes", "flush_operations", "unmap_operations"):
                        if mutate and key != "unmap_operations":
                            if final[key] <= baseline[key]:
                                raise RuntimeError(f"{case} missing {key}")
                        elif final[key] != baseline[key]:
                            raise RuntimeError(f"{case} unexpected {key}: {baseline[key]} -> {final[key]}")
                    if case == "native" and final["rd_operations"] != baseline["rd_operations"]:
                        raise RuntimeError("Production kernel accessed the surrogate")
                    if case not in ("native", "model") and final["rd_operations"] <= baseline["rd_operations"]:
                        raise RuntimeError(f"{case} did not exercise AHCI")
                    qmp.call("quit")
                finally:
                    qmp.stream.close()
                    qmp.sock.close()
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=10)
    if mutate:
        counters = re.search(rb"writes=(\d+) flushes=(\d+) verified=(\d+)", log.read_bytes())
        if not counters:
            raise RuntimeError("missing commit counters")
        writes, flushes, verified = map(int, counters.groups())
        if not writes or writes != verified or flushes < writes or final["wr_bytes"] - baseline["wr_bytes"] != writes * 4096:
            raise RuntimeError("I/O accounting mismatch")
        print(f"PASS {case}, {writes} pages flushed and verified", flush=True)
        return
    if before != digest(disk):
        raise RuntimeError(f"{case} changed the SSD image")
    print(f"PASS {case}, unchanged SSD, no writes, flushes or discards", flush=True)


def main():
    with tempfile.TemporaryDirectory(prefix="air72-ssd-") as tmp:
        tmp = Path(tmp)
        disk = fixture(tmp)

        def image(kernel, width):
            return build_iso(str(ROOT), str(tmp), width, 800, os.environ.copy(),
                             kernel_path=BUILD / kernel / "srvros.elf", immediate=True,
                             cmdline="srvros.log=debug srvros.storage=ram")

        iso = image("air72-ssd-vm", 1280)
        trial(tmp, iso, disk, "close", b"mounted /ssd type=ext4 mode=ro")
        trial(tmp, iso, disk, "browse", b"mounted /ssd type=ext4 mode=ro")
        trial(tmp, iso, disk, "model", b"refused phase=identify")
        trial(tmp, image("kernel", 1024), disk, "native", b"unknown command: ssd")
        # Set needs_recovery with a matching CRC, isolating the clean-state check.
        with disk.open("r+b", buffering=0) as f:
            sb = START * 512 + 1024
            f.seek(sb)
            clean = f.read(1024)
            dirty = bytearray(clean)
            dirty[96] |= 4
            struct.pack_into("<I", dirty, 1020, crc32c(dirty[:1020]))
            f.seek(sb)
            f.write(dirty)
            trial(tmp, iso, disk, "recovery", b"ext4 refused")
            f.seek(sb)
            f.write(clean)
        for case, offset, marker in (
            ("gpt", (SECTORS - 1) * 512 + 16, b"refused phase=gpt"),
            ("uuid", START * 512 + 1024 + 104, b"refused phase=filesystem"),
            ("checksum", START * 512 + 1024 + 1020, b"ext4 refused"),
        ):
            with disk.open("r+b", buffering=0) as f:
                f.seek(offset)
                original = f.read(1)
                f.seek(offset)
                f.write(bytes([original[0] ^ 1]))
                trial(tmp, iso, disk, case, marker)
                f.seek(offset)
                f.write(original)


if __name__ == "__main__":
    main()
