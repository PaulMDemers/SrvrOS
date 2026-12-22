#!/usr/bin/env python3
"""Compile and link a kernel from sources in SrvrOS, then boot its exact bytes."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from native_cc_smoke import ROOT, run_guest

KERNEL_STEPS = b"""cd /fat/sdk/bootstrap
mv /fat/sdk/runtime.o /fat/sdk/seed.o
echo hide-runtime=$?
make
echo bootstrap=$?
mv /fat/bin/cc /fat/bin/seed-cc
echo hide-seed=$?
cd /fat/sdk/kernel
make
echo kernel-build=$?
"""
WORKFLOW = KERNEL_STEPS + b"echo KERNEL_BUILD_DONE\n"
MARKER = b"srvros: native TinyCC kernel"


def fsck(wait, serial):
    serial.sendall(b"fsck /fat\n")
    wait(b"exfat-check:", 60)
    wait(b"srv> ", 60)


def build(qmp, wait, serial, evidence, output):
    if MARKER in output:
        raise RuntimeError("expected normal seed kernel")
    serial.sendall(b"run /fat/bin/sh /fat/kernel-test/build.sh\n")
    wait(b"KERNEL_BUILD_DONE", 3600)
    wait(b"srv> ", 30)
    for step in (b"hide-runtime", b"bootstrap", b"hide-seed", b"kernel-build"):
        if step+b"=0" not in output:
            raise RuntimeError(f"guest step failed: {step!r}")
    expected = (ROOT/"build/native-kernel/src/sources").read_bytes().splitlines()
    actual = [line[3:] for line in output.splitlines() if line.startswith(b"CC ")]
    if expected != actual:
        raise RuntimeError("guest compilation log does not match the kernel source list")
    if b"LD srvros.elf (" not in output:
        raise RuntimeError("no guest link result")
    fsck(wait, serial)


def boot(qmp, wait, serial, evidence, output):
    if MARKER not in output or b"srvros: boot complete" not in output:
        raise RuntimeError("missing guest kernel identity")
    serial.sendall(b"run /fat/bin/uname -a\n")
    wait(b"srvros srvros ", 30)
    wait(b"exited status=0", 30)
    wait(b"srv> ", 30)
    fsck(wait, serial)


def run(disk, evidence, workflow, qemu, kernel=None):
    evidence.mkdir(parents=True, exist_ok=True)
    (evidence/"failure.ppm").unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="kernel-vm-") as tmp:
        iso = build_iso(str(ROOT), tmp, 1280, 800, os.environ.copy(), kernel_path=kernel)
        if kernel:
            staged = Path(tmp)/"from-iso.elf"
            subprocess.run(["xorriso", "-osirrox", "on", "-indev", iso, "-extract",
                            "/boot/srvros.elf", staged], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if staged.read_bytes() != kernel.read_bytes():
                raise RuntimeError("kernel changed during boot staging")
            shutil.copyfile(iso, evidence.parent/"srvros-native.iso")
        run_guest(qemu, disk, evidence, Path(tmp), iso, workflow)


def verify_objects(fixture):
    root = ROOT / "build/native-kernel/src"
    sources = (root / "sources").read_text().splitlines()
    objects = list(fixture.entries(fixture.read("sdk/kernel/obj")))
    if len(objects) != len(sources):
        raise RuntimeError("unexpected guest object count")
    for index, source in enumerate(sources):
        if fixture.read("sdk/kernel/" + source) != (root / source).read_bytes():
            raise RuntimeError("guest source mismatch: " + source)
        data = fixture.read(f"sdk/kernel/obj/k{index}.o")
        if not data.startswith(b"\x7fELF\x02\x01") or data[16:20] != b"\x01\0\x3e\0":
            raise RuntimeError("expected an x86-64 relocatable object for " + source)


def verify_boot(disk, evidence, qemu):
    fixture = ExfatFixture(disk.read_bytes())
    verify_objects(fixture)
    data = fixture.read("sdk/kernel/srvros.elf")
    if not data.startswith(b"\x7fELF\x02\x01") or MARKER not in data:
        raise RuntimeError("missing guest ELF")
    kernel = evidence/"srvros.elf"
    kernel.write_bytes(data)
    digest = hashlib.sha256(data).hexdigest()
    print("Guest kernel SHA-256", digest, flush=True)
    del fixture
    run(disk, evidence/"boot", boot, qemu, kernel)
    print("Guest kernel build and boot passed", evidence)


def run_interactive(disk, qemu):
    # The backing disk is read-only for this session. The user's build survives
    # both a crash during boot and any edits made under the experimental kernel.
    disk = disk.resolve()
    try:
        data = ExfatFixture(disk.read_bytes()).read("sdk/kernel/srvros.elf")
    except (FileNotFoundError, StopIteration):
        raise SystemExit("No guest kernel found. Run make smoke-native-kernel or supply a built disk.")
    with tempfile.TemporaryDirectory(prefix="kernel-run-") as tmp:
        kernel = Path(tmp)/"srvros.elf"
        kernel.write_bytes(data)
        print("Booting guest kernel SHA-256", hashlib.sha256(data).hexdigest(), flush=True)
        iso = build_iso(str(ROOT), tmp, 1280, 800, os.environ.copy(), kernel_path=kernel)
        subprocess.run([qemu, "-M", "q35", "-smp", "1", "-m", "512M", "-boot", "d",
                        "-cdrom", iso, "-serial", "stdio", "-no-reboot",
                        "-drive", "if=none,id=disk,format=raw,snapshot=on,file="+str(disk).replace(",", ",,"),
                        "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=disk,bus=ahci.0",
                        "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=Path, help="boot the kernel from this exFAT disk in a snapshot")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    if args.run:
        return run_interactive(args.run, args.qemu)
    evidence = ROOT/"build/review/native-kernel"
    evidence.mkdir(parents=True, exist_ok=True)
    disk = evidence/"guest.exfat"
    initial = ExfatFixture((ROOT/"build/srvros-kernel.exfat").read_bytes())
    initial.add_directory_files("kernel-test", {"build.sh": WORKFLOW})
    if list(initial.entries(initial.read("sdk/kernel/obj"))):
        raise RuntimeError("expected an empty object directory")
    if any(n in ("kbuild", "srvros.elf") for n,_ in initial.entries(initial.read("sdk/kernel"))):
        raise RuntimeError("expected clean kernel sources")
    disk.write_bytes(initial.data)
    del initial
    run(disk, evidence/"build", build, args.qemu)
    verify_boot(disk, evidence, args.qemu)


if __name__ == "__main__":
    main()
