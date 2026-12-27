#!/usr/bin/env python3
"""Run one trusted developer image in QEMU. Writes are temporary by default."""
import argparse
from pathlib import Path
import subprocess

from selfhost_smoke import ovmf_args, rng_devices


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--online", action="store_true")
    parser.add_argument("--persistent", action="store_true")
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--serial", action="store_true", help="use only the serial monitor")
    args = parser.parse_args()
    if not args.image.is_file() or args.image.is_symlink():
        parser.error("expected a regular image file")
    network = (["-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0,disable-legacy=on"]
               if args.online else ["-nic", "none"])
    image = str(args.image.resolve()).replace(",", ",,")
    snapshot = "off" if args.persistent else "on"
    return subprocess.call([
        "qemu-system-x86_64", "-M", "q35", "-smp", "1", "-m", "3072M",
        *(["-accel", "kvm"] if args.kvm else []), *ovmf_args(), *rng_devices(), *network,
        "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
        "-drive", f"if=none,id=stick,format=raw,snapshot={snapshot},file={image}",
        "-device", "usb-storage,drive=stick,bus=xhci.0,removable=on,bootindex=1",
        "-serial", "stdio", "-monitor", "none", *(["-display", "none"] if args.serial else []),
    ])


if __name__ == "__main__":
    raise SystemExit(main())
