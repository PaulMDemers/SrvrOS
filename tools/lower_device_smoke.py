#!/usr/bin/env python3
"""Rehearse the lower-priority device monitor paths on disposable Q35 media."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from displayd_resolution_smoke import (
    build_iso, choose_port, connect_serial, has_fatal_exception, read_until,
)


def run_guest(qemu, iso, options, cases, log):
    port = choose_port(38001, 42000)
    command = [qemu, "-M", "q35", "-m", "512", "-cdrom", iso, "-boot", "d",
               "-display", "none", "-monitor", "none", "-nic", "none", "-no-reboot",
               "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on",
               "-device", "qemu-xhci", *options]
    transcript = bytearray()
    with log.with_suffix(".qemu.log").open("wb") as stderr:
        process = subprocess.Popen(command, stdout=stderr, stderr=stderr)
        try:
            with connect_serial(port, 15) as serial:
                serial.settimeout(0.2)
                initial = read_until(serial, b"srv> ", 40)
                transcript.extend(initial)
                if b"srvros monitor ready" not in initial:
                    raise RuntimeError(f"guest did not reach the monitor, see {log}")
                for name, expected in cases:
                    serial.sendall(name.encode() + b"\n")
                    # Byte expectations cover the full command output between
                    # the final input echo and the next prompt.
                    marker = (expected.encode() if isinstance(expected, str) else
                              b"\rsrv> " + name.encode() + b"\r\n" + expected + b"srv> ")
                    observed = read_until(serial, marker, 15)
                    transcript.extend(observed)
                    if marker not in observed or has_fatal_exception(observed.decode(errors="replace")):
                        raise RuntimeError(f"{name!r} did not produce {marker[:96]!r}, see {log}")
        finally:
            log.write_bytes(transcript)
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    qemu = shutil.which(args.qemu)
    if qemu is None:
        parser.error(f"QEMU executable unavailable: {args.qemu}")
    root = Path(__file__).resolve().parents[1]
    output = root / "build" / "review" / "lower-device-smoke"
    output.mkdir(parents=True, exist_ok=True)
    absence = [
        ("sdhci", "sdhci: unavailable"),
        ("camera", "camera: absent"),
        ("camera capture", "camera: capture unavailable state=absent"),
        ("smc-probe als", "smc-probe: unavailable or busy"),
        ("smc-probe keyboard", "smc-probe: unavailable or busy"),
        ("charger-policy 80 70", "usage: charger-policy"),
        ("charger-policy 70 80", "preview=1 action=firmware reason=no-fresh-battery-sample"),
        ("charger-policy off", "preview=1 action=firmware reason=off"),
    ]
    with tempfile.TemporaryDirectory(prefix="srvros-lower-devices-") as directory:
        iso = build_iso(str(root), directory, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.smc=read-only srvros.usb-camera=probe")
        run_guest(qemu, iso, [], absence, output / "absent.log")
        # QEMU models an SDHC card with a 4 GiB backing file. Only two
        # sectors are allocated in the sparse base. Guest writes go to a snapshot.
        card = Path(directory) / "sdhc.raw"
        sectors = {lba: hashlib.shake_256(f"srvros test sector {lba}".encode()).digest(512)
                   for lba in (0, 257)}
        with card.open("wb") as media:
            media.truncate(4 * 1024**3)
            for lba, sector in sectors.items():
                media.seek(lba * 512)
                media.write(sector)
        cases = [
            (f"sdhci {lba}", f"blocks=8388608 lba={lba} sha256={hashlib.sha256(sector).hexdigest()} retired=1")
            for lba, sector in sectors.items()
        ]
        cases += [("sdhci 4294967295", "sdhci: read unavailable initialized=1 stage=12 retired=1"), cases[0]]
        run_guest(qemu, iso, ["-device", "sdhci-pci", "-drive",
                   f"if=none,id=sdmedia,file={card},format=raw,snapshot=on",
                   "-device", "sd-card,drive=sdmedia"], cases, output / "sdhc.log")
    print(f"lower device smoke: PASS, see {output}")


if __name__ == "__main__":
    main()
