#!/usr/bin/env python3
"""Verify the block-to-file SDHC path with disposable QEMU media."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile

from desktop_foundation_smoke import QMP
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from lower_device_smoke import run_guest


def sha256_file(path):
    with path.open("rb") as image:
        return hashlib.file_digest(image, "sha256").hexdigest()


def make_card(root, image, files):
    subprocess.run([sys.executable, str(root / "tools/mk_exfat_image.py"), str(image)], check=True)
    volume = ExfatFixture(image.read_bytes())
    volume.add_directory_files("sdproof", files)
    with image.open("wb") as card:
        card.write(volume.data)
        card.truncate(4 * 1024**3)


def force_data_timeout(qmp_path, qtest_path):
    qmp = QMP(qmp_path)
    try:
        devices = [device for bus in qmp.call("query-pci") for device in bus["devices"]]
        host, = [device for device in devices if device.get("qdev_id") == "sdhost"]
        bar, = [region for region in host["regions"] if region["bar"] == 0]
    finally:
        qmp.stream.close()
        qmp.sock.close()
    base = bar["address"]
    identity = host["id"]["vendor"], host["id"]["device"]
    if identity != (0x1b36, 7) or base <= 0 or bar["size"] != 256:
        raise RuntimeError(f"Unexpected QEMU SDHCI identity {identity}, BAR0 {bar}")

    # SDHCI Force Event for Error Interrupt Status, bit 4: Data Timeout.
    # QEMU's sd-card backend does not propagate a host blk_pread EIO to SDHCI.
    # Latch a controller-visible error while the card is still present.
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as connection:
        connection.settimeout(5)
        connection.connect(str(qtest_path))
        with connection.makefile("rwb", buffering=0) as channel:
            channel.write(f"writew {base + 0x52:#x} 0x0010\n".encode())
            if channel.readline().strip() != b"OK":
                raise RuntimeError("QTest force-event write failed")
            channel.write(f"readl {base + 0x30:#x}\n".encode())
            answer = channel.readline().split()
            if len(answer) != 2 or answer[0] != b"OK":
                raise RuntimeError("QTest SDHCI status read failed")
            status = int(answer[1], 16)
    if status & 0x00108000 != 0x00108000:
        raise RuntimeError(f"No SDHCI Data Timeout was latched ({status:#x})")
    return f"{status:#010x}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    qemu = shutil.which(args.qemu)
    if not qemu:
        parser.error(f"QEMU executable unavailable: {args.qemu}")

    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/sdhci-volume-smoke"
    out.mkdir(parents=True, exist_ok=True)
    receipt = out / "receipt.json"
    receipt.unlink(missing_ok=True)
    payload = b"".join(f"{i:03d} {hashlib.sha256(str(i).encode()).hexdigest()}\n".encode() for i in range(193))
    wire_payload = payload.replace(b"\n", b"\r\n")
    other = b"Uncached SD data sector for the controller fault test.\n" * 90
    attach = ("sdhci attach", "sdhci: sd0 read-only ready")
    mount = ("mount sd0 /sd", "mount: sd0 on /sd type=exfat")
    read = ("cat /sd/sdproof/known.txt", wire_payload)
    unreadable = ("cat /sd/sdproof/known.txt", "cat: not found: /sd/sdproof/known.txt")
    unmount = ("unmount /sd", "exfat: unmounted /sd")

    with tempfile.TemporaryDirectory(prefix="srvros-sdhc-", dir="/tmp") as directory:
        temporary = Path(directory)
        iso = build_iso(str(root), directory, 800, 600, os.environ.copy(), cmdline="srvros.storage=ram")
        host = ["-device", "sdhci-pci,id=sdhost"]
        run_guest(qemu, iso, host, [
            ("sdhci attach", "sdhci: attach refused"),
            ("mount sd0 /sd", "mount: no such block device: sd0"),
        ], out / "absent-card.log")
        absent = (out / "absent-card.log").read_bytes()
        if not re.search(rb"sdhci: card unavailable stage=4 retired=1\r?\n", absent):
            raise RuntimeError("Empty slot did not prove card absence and controller retirement")

        image = temporary / "card.raw"
        make_card(root, image, {"known.txt": payload, "fault.txt": other})
        before = sha256_file(image)
        media = [*host, "-drive", f"if=none,id=sdmedia,file={image},format=raw,cache=writethrough",
                 "-device", "sd-card,drive=sdmedia"]
        run_guest(qemu, iso, media, [attach,
            ("filesystems", "filesystem: exfat probe=yes check=yes"),
            ("mount missing sd0 /sd", "mount: unknown filesystem: missing"),
            ("mount sd0 /sd extra", "usage: mount"),
            ("mount auto sd0 /sd", "mount: sd0 on /sd type=exfat mode=ro"),
            ("mount", "exfat: /sd device=sd0"),
            ("mount sd0 /alias", "mount: failed"),
            ("df /sd/sdproof/known.txt", "df: /sd type=exfat device=sd0 mode=ro"),
            ("df /sd2", "df: not mounted"),
            ("fsck /sd", "errors=0 ok"),
            ("fsck /sd/sdproof", "fsck: not mounted"),
            ("sync", "sync: complete"),
            ("unmount /sd extra", "unmount: unexpected argument"), read, unmount,
            ("df /sd", "df: not mounted"),
            ("mount exfat sd0 /sd", "mount: sd0 on /sd type=exfat mode=ro"), read,
            ("write /sd/sdproof/known.txt MUTATION", "write: failed"), read,
            ("sdhci detach", "sdhci: detach refused"), unmount,
            ("sdhci detach", "sdhci: sd0 offline retired=1"), unreadable,
            ("mount sd0 /sd", "mount: failed"),
        ], out / "read-only.log")
        after_normal = sha256_file(image)
        if before != after_normal:
            raise RuntimeError("Backing image changed during read-only trial")

        qmp_path = temporary / "qmp"
        qtest_path = temporary / "qtest"
        injected = None

        def fault_cases():
            nonlocal injected
            yield attach
            yield mount
            yield read  # Seed the block cache before the next file hits the controller.
            injected = force_data_timeout(qmp_path, qtest_path)
            yield "cat /sd/sdproof/fault.txt", "cat: not found: /sd/sdproof/fault.txt"
            yield unreadable
            yield unmount
            yield "mount sd0 /sd", "mount: failed"

        run_guest(qemu, iso, [*media, "-qmp", f"unix:{qmp_path},server=on,wait=off",
                  "-qtest", f"unix:{qtest_path},server=on,wait=off", "-qtest-log", "/dev/null"],
                  fault_cases(), out / "read-error.log")
        fault = (out / "read-error.log").read_bytes()
        if not re.search(rb"sdhci: read fault lba=\d+ offline=1 retired=1\r?\n", fault):
            raise RuntimeError("Controller error did not prove block invalidation and retirement")
        after_fault = sha256_file(image)
        if before != after_fault:
            raise RuntimeError("Backing image changed during I/O failure trial")

    receipt.write_text(json.dumps({
        "file_bytes": len(payload), "file_sha256": hashlib.sha256(payload).hexdigest(),
        "image_before": before, "image_after_read_only": after_normal,
        "image_after_fault": after_fault, "injected_sdhci_status": injected,
        "cases": ["empty-slot", "storage-commands", "read-only", "controller-data-timeout"],
    }, indent=2) + "\n")
    print(f"SDHC volume smoke: PASS, see {receipt}")


if __name__ == "__main__":
    main()
