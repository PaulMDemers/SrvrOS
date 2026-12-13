#!/usr/bin/env python3
"""Verify one modeled xHCI JPEG capture and absent-camera refusal in QEMU."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from lower_device_smoke import run_guest


WIDTH, HEIGHT, TILE = 32, 24, 8
PALETTE = (
    (240, 32, 32), (32, 224, 64), (48, 64, 240), (248, 208, 32),
    (24, 208, 224), (216, 48, 192), (240, 240, 240), (24, 24, 24),
    (232, 128, 32), (104, 56, 192), (48, 136, 112), (136, 136, 136),
)


def pattern_pixels():
    columns = WIDTH // TILE
    return bytes(component for y in range(HEIGHT) for x in range(WIDTH)
                 for component in PALETTE[(y // TILE) * columns + x // TILE])


def write_pattern(cjpeg, path):
    ppm = f"P6\n{WIDTH} {HEIGHT}\n255\n".encode() + pattern_pixels()
    subprocess.run([cjpeg, "-strict", "-baseline", "-quality", "95", "-sample", "1x1", "-outfile", str(path)],
                   input=ppm, check=True)


def verify_jpeg(djpeg, path):
    ppm = subprocess.check_output([djpeg, "-strict", "-pnm", "-rgb", str(path)])
    header = f"P6\n{WIDTH} {HEIGHT}\n255\n".encode()
    if not ppm.startswith(header):
        raise RuntimeError(f"Decoded {path.name} with unexpected dimensions or format")
    pixels = ppm[len(header):]
    expected = pattern_pixels()
    if len(pixels) != len(expected):
        raise RuntimeError(f"Decoded {path.name} with an unexpected pixel count")
    maximum = max(abs(observed - target) for observed, target in zip(pixels, expected))
    if maximum > 3:
        raise RuntimeError(f"Decoded {path.name} differs from the test pattern by {maximum} levels")
    return maximum


def make_exfat(root, image):
    subprocess.run([sys.executable, str(root / "tools/mk_exfat_image.py"), str(image)], check=True)
    volume = ExfatFixture(image.read_bytes())
    volume.copy_file_aliases()
    image.write_bytes(volume.data)


def verify_absent_camera(root, qemu, log):
    with tempfile.TemporaryDirectory(prefix="srvros-uvc-absent-") as directory:
        iso = build_iso(str(root), directory, 800, 600, os.environ.copy(),
                        cmdline="srvros.storage=ram srvros.usb-camera=probe srvros.usb-storage=rw")
        scratch = Path(directory) / "scratch.exfat"
        make_exfat(root, scratch)
        media = ["-drive", f"if=none,id=scratch,format=raw,file={scratch},cache=writethrough",
                 "-device", "usb-storage,drive=scratch"]
        target = "/cam/camera-absent.jpg"
        control = "/cam/camera-control.txt"
        run_guest(qemu, iso, media, [
            ("camera", "camera: absent"),
            ("mount usb0 /cam", "mount: usb0 on /cam type=exfat"),
            (f"write {control} writable", f"write: {control} 8 bytes"),
            (f"camera capture {target}", "camera: capture unavailable state=absent"),
            (f"cat {target}", f"cat: not found: {target}"),
            (f"cat {control}", b"writable\r\n"),
            ("unmount /cam", "exfat: unmounted /cam"),
        ], log)
        volume = ExfatFixture(scratch.read_bytes())
        filenames = {name for name, _ in volume.entries(volume.chain(volume.root))}
        if "camera-absent.jpg" in filenames or volume.read("camera-control.txt") != b"writable":
            raise RuntimeError("Unexpected files in the QEMU backing image after refusal")


def reopen_exfat(root, driver, directory, captured_file, log):
    image = directory / "camera.exfat"
    make_exfat(root, image)
    with log.open("wb") as output:
        subprocess.run([driver, str(image), "camera-save", str(captured_file)],
                       stdout=output, stderr=subprocess.STDOUT, check=True)
        subprocess.run([driver, str(image), "allocation-check"],
                       stdout=output, stderr=subprocess.STDOUT, check=True)
    return ExfatFixture(image.read_bytes()).read("capture.jpg")


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--xhci-host", type=Path, default=root / "build/tests/xhci-host")
    parser.add_argument("--exfat-host", type=Path, default=root / "build/tests/exfat-driver")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    cjpeg, djpeg = shutil.which("cjpeg"), shutil.which("djpeg")
    if not cjpeg or not djpeg:
        parser.error("cjpeg and djpeg from libjpeg-turbo are required")
    qemu = shutil.which(args.qemu)
    if not qemu:
        parser.error(f"QEMU executable unavailable: {args.qemu}")

    output = root / "build/review/uvc-capture-smoke"
    output.mkdir(parents=True, exist_ok=True)
    receipt = output / "receipt.json"
    receipt.unlink(missing_ok=True)
    capture = output / "capture.jpg"
    capture.unlink(missing_ok=True)
    pattern = output / "known-pattern.jpg"
    write_pattern(cjpeg, pattern)

    with tempfile.TemporaryDirectory(prefix="srvros-uvc-capture-") as directory:
        directory = Path(directory)
        result = subprocess.run([str(args.xhci_host.resolve()), "--uvc-capture", str(pattern), str(directory)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        log = output / "xhci-model.log"
        log.write_bytes(result.stdout)
        if result.returncode:
            raise RuntimeError(f"Modeled xHCI capture failed, see {log}")
        if sorted(file.name for file in directory.iterdir()) != ["capture.jpg"]:
            raise RuntimeError(f"Unexpected modeled capture files, see {log}")
        captured_file = directory / "capture.jpg"
        data = captured_file.read_bytes()
        if data != pattern.read_bytes():
            raise RuntimeError("Saved JPEG bytes differ from the fixture")
        reopened = reopen_exfat(root, str(args.exfat_host.resolve()), directory, captured_file, output / "exfat.log")
        if reopened != data:
            raise RuntimeError("JPEG reopened from exFAT differs from the modeled capture")
        capture.write_bytes(reopened)
        maximum_error = verify_jpeg(djpeg, capture)

    verify_absent_camera(root, qemu, output / "absent-camera.log")
    receipt.write_text(json.dumps({
        "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
        "decoded_width": WIDTH, "decoded_height": HEIGHT,
        "decoded_max_channel_error": maximum_error,
        "cases": ["capture", "incomplete", "bulk-timeout", "slot-retirement-failure", "exfat-reopen", "qemu-camera-absent"],
    }, indent=2) + "\n")
    print(f"USB webcam JPEG: PASS, see {receipt}")


if __name__ == "__main__":
    main()
