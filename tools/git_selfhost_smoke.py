"""Clone the published SrvrOS tree in the guest and build and boot a USB image."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from devkit.https import sources
from devkit.stage import ROOT, SDK, command as generate
from devkit_smoke import check_run
from exfat_test_image import check_clean_image
from git_https_smoke import devices
from install_devkit_https import read_disk
from native_system_smoke import boot
from selfhost import checkout
from selfhost_smoke import (command, run_guest, ovmf_args, rebuild,
                            usb_session)
import selfhost_usb


def checkout_sources(sdk):
    checkout.generate(SDK, sdk/"checkout.edits")
    shutil.copyfile(ROOT/"tools/selfhost/checkout.c", sdk/"checkout.c")
    lines = ["set -e", "source /devkit/sdk/env.sh", "cd /devkit", "dhcp",
             "git --version", "cc -Isdk/git/zlib -o apply-sdk sdk/checkout.c sdk/git/libz.a"]
    for module, oid in checkout.pins().items():
        if not module:
            location = "/devkit/os"
            lines.append(f"git clone --revision={oid} https://github.com/PaulMDemers/SrvrOS.git os")
        else:
            nested = module.startswith("ports/")
            lines.append("cd /out/ports" if nested else "cd /devkit/os")
            option = "--directory=/out/ports " if module == "ports" else ""
            lines.append("git submodule update --init " + option + module.removeprefix("ports/"))
            location = ("/out/" if nested or module == "ports" else "/devkit/os/") + module
        lines.extend(["cd "+location, "git rev-parse HEAD", "echo Checked-out "+(module or "SrvrOS")])
    lines.append("/devkit/apply-sdk /devkit/sdk/checkout.edits")
    (sdk/"checkout.sh").write_text("\n".join(lines)+"\n")


def run(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    disk, out = base/"work.exfat", base/"ports.exfat"
    if args.installed:
        shutil.copyfile(args.installed, disk)
    else:
        sources(disk, args.ca, checkout=checkout_sources)
    generate(ROOT/"tools/mk_exfat_image.py", out, "--work-disk-1g")
    extra = devices(disk, args.kvm)
    extra += ["-drive", f"if=none,id=ports,file={out},format=raw",
              "-device", "virtio-blk-pci,drive=ports,disable-legacy=on"]
    image = base/"srvros.img"

    def build(qmp, wait, serial, evidence, output):
        usb_session(output, args.image)
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 120)
        command(serial, wait, "mount exfat virtio1 /out", b"type=exfat mode=rw", 120)
        if not args.installed:
            if not check_run(serial, wait, output, "build.sh", [b"GIT_HTTPS_READY"]):
                raise RuntimeError("native Git build failed")
            print("Built Git, TLS and curl", flush=True)
        expected = [oid.encode() for oid in checkout.pins().values()]
        if not check_run(serial, wait, output, "checkout.sh", expected) or b"CHECKOUT_READY " not in output:
            raise RuntimeError("guest checkout or source preparation failed")
        print("Verified GitHub clone and pinned submodules", flush=True)
        rebuild(wait, serial, output, usb=True)
        command(serial, wait, "run /build/sdk/system/mkiso export-usb", b"USB exported ", 1800)
        for volume in ("/devkit", "/out"):
            command(serial, wait, "fsck "+volume, b"leaks=0 fat=0 errors=0 ok", 600)
        command(serial, wait, "sync", b"sync: complete", 600)

    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, base, Path(tmp), args.image.resolve(), build,
                  "3072M", usb_boot=True, extra_devices=extra)
    for volume in disk, out:
        print(check_clean_image(volume), flush=True)
    with read_disk(out) as fs:
        image.write_bytes(fs.read("srvros.img"))
    selfhost_usb.esp_extent(image)
    print("Guest USB image", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
    boot_image(args, image, base/"boot")


def boot_image(args, image, logs):
    logs.mkdir()
    def test(qmp, wait, serial, evidence, output):
        usb_session(output, image)
        boot(qmp, wait, serial, evidence, output)
    flags = [*(["-accel", "kvm"] if args.kvm else []), *ovmf_args(), "-nic", "none"]
    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, logs, Path(tmp), image, test, "2048M",
                  usb_boot=True, extra_devices=flags)
    print("Offline USB boot and desktop passed", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("evidence", type=Path)
    p.add_argument("--installed", type=Path, help="freshly built source disk before cloning")
    p.add_argument("--ca", type=Path, default=Path("/etc/ssl/certs/ca-certificates.crt"))
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--kvm", action="store_true")
    run(p.parse_args())
