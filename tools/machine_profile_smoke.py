#!/usr/bin/env python3
"""Boot one observation-only SrvrOS ISO under Q35 with different SMBIOS records."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from displayd_frame_smoke import stop_process
from hardware_boot_smoke import wait_for
from uefi_usb_smoke import default_ovmf_path


BUILD = Path(__file__).resolve().parents[1] / "build"
CONFIG = """timeout: 0
serial: yes

/SrvrOS machine identification
    protocol: limine
    path: boot():/boot/srvros.elf
    cmdline: srvros.machine=observe
    module_path: boot():/boot/machine.probe
    module_string: srvros-machine-probe-v1
"""

# Independent expectations from the unit records, not the kernel's lookup table.
MACHINES = (
    ("MacBookAir6,1", "Mac-35C1E88140C3E6CF", "xhci", "0290", 1),
    ("MacBookAir6,2", "Mac-7DF21CB3ED6977E5", "xhci", "0291", 1),
    ("MacBookAir7,1", "Mac-9F18E312C5C2BF0B", "xhci", "0290", 1),
    ("MacBookAir7,2", "Mac-937CB26E2E02BB01", "xhci", "0291", 1),
    ("MacBookPro8,1", "Mac-94245B3640C91C81", "ehci", "0245", 1),
    ("MacBookPro11,2", "Mac-3CBD00234E554E41", "xhci", "0262", 2),
    ("MacBookPro12,1", "Mac-E43C1C25D4880AD6", "xhci", "0273", 2),
)


def build_iso(output):
    """Publish only the ordinary kernel, Limine EFI boot image and probe entry."""
    if output.is_symlink() or (output.exists() and not output.is_file()):
        raise ValueError(f"Expected a regular ISO output file at {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        tree = Path(directory) / "tree"
        limine = tree / "boot/limine"
        limine.mkdir(parents=True)
        shutil.copyfile(BUILD / "kernel/srvros.elf", tree / "boot/srvros.elf")
        shutil.copyfile(BUILD / "limine-binary/limine-uefi-cd.bin", limine / "limine-uefi-cd.bin")
        (tree / "boot/machine.probe").write_bytes(b"srvros-machine-probe-v1\n")
        (limine / "limine.conf").write_bytes(CONFIG.encode("ascii"))
        iso = Path(directory) / "probe.iso"
        subprocess.run([
            "xorriso", "-as", "mkisofs", "-quiet", "-R", "-r", "-J",
            "--efi-boot", "boot/limine/limine-uefi-cd.bin",
            "-efi-boot-part", "--efi-boot-image", "--protective-msdos-label",
            "-o", iso, tree,
        ], check=True, timeout=90)
        iso.replace(output)


def cases():
    prefix = "machine-profile: v=1 source=smbios status="
    for model, board, controller, topcase, scale in MACHINES:
        expected = (f"{prefix}matched model={model} input={controller} "
                    f"topcase={topcase} scale_hint={scale} mode=observe")
        yield model.replace(",", "-"), model, board, [expected]

    def refused(*reasons):
        return [f"{prefix}{reason} model=none input=none topcase=0000 scale_hint=1 mode=observe"
                for reason in reasons]

    yield "crossed-air", "MacBookAir6,1", "Mac-7DF21CB3ED6977E5", refused("unsupported")
    # A hypervisor can omit Type 2 or supply its own non-Apple board by default.
    no_profile = refused("missing", "unsupported", "malformed", "conflict")
    yield "model-only", "MacBookAir7,2", None, no_profile
    yield "generic", None, None, no_profile


def boot(args, iso, logs, name, model, board, expected):
    serial = logs / f"{name}.log"
    command = [
        args.qemu, "-M", "q35", "-m", "512M", "-boot", "d",
        "-drive", f"if=pflash,format=raw,readonly=on,file={str(args.ovmf).replace(',', ',,')}",
        "-drive", f"media=cdrom,format=raw,readonly=on,file={str(iso).replace(',', ',,')}",
        "-nic", "none", "-display", "none", "-monitor", "none", "-no-reboot",
        "-serial", f"file:{serial}",
    ]
    for record, product in ((1, model), (2, board)):
        if product:
            command += ["-smbios", f"type={record},manufacturer=Apple Inc.,product={product.replace(',', ',,')}"]
    with (logs / f"{name}-qemu.log").open("wb") as errors:
        process = subprocess.Popen(command, stdout=errors, stderr=errors)
        try:
            end = "machine-profile-end: observation complete before PCI startup"
            wait_for(serial, lambda s: end + "\n" in s, process, 60)
        finally:
            stop_process(process)
    # Include any serial bytes emitted after the first completion read.
    text = serial.read_text(errors="replace")
    markers = [line for line in text.splitlines() if line.startswith("machine-profile:")]
    if text.splitlines().count(end) != 1 or "idt: testing breakpoint" in text:
        raise RuntimeError(f"{name} continued past the probe boundary. See {serial}")
    if len(markers) != 1 or markers[0] not in expected:
        raise RuntimeError(f"{name} expected one of {expected}, got {markers}. See {serial}")
    print(f"PASS {name} {markers[0]}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--ovmf", type=Path, default=default_ovmf_path())
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--build-only", type=Path, help="Write the probe ISO and exit")
    mode.add_argument("--image", type=Path, help="Boot an existing probe ISO without rebuilding")
    args = parser.parse_args()
    if args.build_only:
        build_iso(args.build_only)
        print(f"{hashlib.sha256(args.build_only.read_bytes()).hexdigest()}  {args.build_only}")
        return
    if not args.ovmf.is_file():
        parser.error("Provide the OVMF code file via --ovmf or OVMF_CODE")
    if args.image and not args.image.is_file():
        parser.error("--image requires a regular ISO file")
    review = BUILD / "review/machine-profile"
    review.mkdir(parents=True, exist_ok=True)
    logs = Path(tempfile.mkdtemp(dir=review, prefix="run-"))
    with tempfile.TemporaryDirectory() as directory:
        iso = args.image or Path(directory) / "probe.iso"
        if not args.image:
            build_iso(iso)
        digest = hashlib.sha256(iso.read_bytes()).hexdigest()
        print(f"ISO SHA-256 {digest}\nLogs {logs}", flush=True)
        for case in cases():
            boot(args, iso, logs, *case)
        if hashlib.sha256(iso.read_bytes()).hexdigest() != digest:
            raise RuntimeError("Probe ISO changed during the test")
        (logs / "image.sha256").write_text(digest + "\n")


if __name__ == "__main__":
    main()
