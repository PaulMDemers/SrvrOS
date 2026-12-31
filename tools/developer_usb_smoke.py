#!/usr/bin/env python3
"""Cold-boot a disposable copy of a single-drive SrvrOS developer image."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from developer_usb import MIB, WORK
from exfat_test_image import check_clean_image
from selfhost_smoke import command, ovmf_args, rng_devices, run_guest


def shell(wait, serial, output):
    serial.sendall(b"workspace shell\n")
    wait(b"srvsh ready", 60)
    wait(b"/out/srvros-work $ ", 60)

    def run(line, expected=None, timeout=300):
        if isinstance(expected, str):
            expected = expected.encode()
        start = len(output)
        packet = (line + "; echo DEV_STATUS=$?\n").encode()
        if len(packet) > 120:
            raise ValueError("command exceeds console input buffer")
        serial.sendall(packet)
        wait(b"\nDEV_STATUS=", timeout)
        wait(b" $ ", 30)
        text = bytes(output[start:]).replace(b"\r", b"").splitlines()
        if b"DEV_STATUS=0" not in text or (expected and not any(expected in ln for ln in text[1:])):
            raise RuntimeError(f"{line} failed: {text[-12:]!r}")
        return text

    return run


def boot(disk, logs, task, kvm=True):
    logs.mkdir()
    def workflow(qmp, wait, serial, evidence, output):
        if (not any(marker in output for marker in
                    (b"init: guest-built system", b"init: guest-built GCC system")) or
                b"workspace: ready at /out/srvros-work" not in output or
                b"exfat: mounted /out from usb0p5" not in output):
            raise RuntimeError("missing developer boot or workspace")
        command(serial, wait, "workspace status", b"state=ready")
        action = task(shell(wait, serial, output), output)
        serial.sendall(b"exit\n")
        wait(b"srv> ", 180)
        command(serial, wait, "workspace sync", b"workspace: flushed", 180)
        command(serial, wait, "fsck /out", b"leaks=0 fat=0 errors=0 ok", 360)
        marker = {"install": b"developer: trial ready", "commit": b"developer: trial committed",
                  "unmount": b"workspace: unmounted; USB writes disabled"}[action or "unmount"]
        command(serial, wait, "workspace "+(action or "unmount"), marker, 1200)
        command(serial, wait, "workspace status", b"workspace: not mounted")

    with tempfile.TemporaryDirectory() as tmp:
        run_guest("qemu-system-x86_64", None, logs, Path(tmp), disk, workflow, "3072M",
                  usb_boot=True, writable_usb=True,
                  extra_devices=[*(["-accel", "kvm"] if kvm else []), *ovmf_args(), *rng_devices(),
                                 "-nic", "none"])


def inspect(disk, scratch):
    digest = hashlib.sha256()
    with disk.open("rb") as fp:
        for _ in range(WORK//MIB):
            digest.update(fp.read(MIB))
        with scratch.open("xb") as out:
            for _ in range((disk.stat().st_size-WORK-MIB)//MIB):
                out.write(fp.read(MIB))
    print(check_clean_image(scratch), end="", flush=True)
    scratch.unlink()
    return digest.digest()


def check_tools(run):
    """Test the installed catalog on the current boot without a second drive."""
    from portkit_packages_smoke import VERSIONS, check_build_generators, check_debugger
    run("cd /build")
    run("export PATH=/out/local/bin:/fat/bin:/")
    receipts = set()
    batch = []
    for name in sorted(VERSIONS):
        batch.append(name)
        if len(batch) == 7:
            receipts.update(run("srvrports check "+" ".join(batch), timeout=900))
            batch = []
    if batch:
        receipts.update(run("srvrports check "+" ".join(batch), timeout=900))
    for name, version in VERSIONS.items():
        if f"checked {name} {version}".encode() not in receipts:
            raise RuntimeError(f"missing receipt for {name}")
    run("g++ -O2 -o vector /out/ports/srvros/gcc/container.cpp")
    run("./vector", "CXX_VECTOR_42")
    check_build_generators(run)
    check_debugger(run, VERSIONS)
    run("python3 -B -S /out/ports/srvros/python3/smoke.py", "CPYTHON_SMOKE_OK")
    run("cd /out/srvros-work")


def exercise(disk, logs, kvm, kernel, catalog, gcc=False):
    count = 0

    def tools(run, output):
        nonlocal count
        run("git -C /out/os rev-parse HEAD")
        if gcc:
            run("gcc -dumpfullversion", b"14.4.0")
            run("srvr check gcc", b"GCC14_REBUILD_OK", 1800)
        run("gcc -O2 -o hello /out/ports/srvros/gcc/probe.c")
        run("./hello", b"GCC_NATIVE_42")
        run("srvr build app Sketch gcc" if gcc else "srvr build app Sketch", b"Sketch.app")
        if catalog:
            check_tools(run)
        else:
            run("srvrports check gcc", b"checked gcc")
        run("echo developer-persisted > marker")
        if kernel:
            first = run("srvr build kernel clean", b"kernel cache saved", 1200)
            count = sum(line.startswith(b"CC ") for line in first)
            if not count or f"kernel compiled={count} reused=0".encode() not in first:
                raise RuntimeError("expected a clean kernel build")
            run("cp /build/sdk/kernel/srvros.elf kernel-smoke.elf")
            run("srvr build kernel", f"compiled=0 reused={count}".encode(), 600)

    def reopen(run, output):
        run("cat marker", b"developer-persisted")
        if gcc:
            run("g++ -dumpfullversion", b"14.4.0")
        run("./hello", b"GCC_NATIVE_42")
        if kernel:
            warm = run("srvr build kernel", f"compiled=0 reused={count}".encode(), 600)
            if b"kernel cache restored" not in warm or b"kernel cache saved" in warm:
                raise RuntimeError("expected cold-boot cache reuse without rewriting")
            run("cmp /build/sdk/kernel/srvros.elf kernel-smoke.elf")
            run("echo '/* rebuild */' >> /build/sdk/kernel/kernel/src/workspace.c")
            edit = run("srvr build kernel", f"compiled=1 reused={count-1}".encode(), 600)
            if b"kernel cache saved" not in edit:
                raise RuntimeError("kernel cache update failed")
        run("cd /out/os/userspace/apps/desksketch")
        run("srvapp inspect ./Sketch.app", b"Sketch")
        run("git rev-parse HEAD")

    before = inspect(disk, logs/"before.exfat")
    for name, task in (("tools", tools), ("reopen", reopen)):
        boot(disk, logs/name, task, kvm)
        if inspect(disk, logs/(name+".exfat")) != before:
            raise RuntimeError("boot partitions changed during normal use")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--kernel", action="store_true")
    parser.add_argument("--catalog", action="store_true")
    parser.add_argument("--gcc", action="store_true", help="test the persistent GCC 14 profile")
    args = parser.parse_args()
    if not args.image.is_file():
        parser.error("expected a regular developer image")
    args.logs.mkdir(parents=True)
    copy = args.logs.resolve()/"test.img"
    shutil.copyfile(args.image, copy)
    exercise(copy, args.logs, args.kvm, args.kernel, args.catalog, args.gcc)
    print("Developer USB cold boots passed", flush=True)
