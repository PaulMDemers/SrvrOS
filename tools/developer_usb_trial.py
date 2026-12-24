#!/usr/bin/env python3
"""Rebuild, install and confirm slot A. Test failed boot on a separate copy."""
import argparse
from pathlib import Path
import shutil
import struct
import tempfile
import zlib

from developer_usb import CONTROL, MIB
from developer_usb_smoke import boot, inspect
from selfhost_smoke import ovmf_args, rng_devices, run_guest


def records(path):
    with path.open("rb") as disk:
        disk.seek(CONTROL)

        def record():
            data = disk.read(512)
            if (len(data) != 512 or zlib.crc32(data[:508]) != int.from_bytes(data[508:], "little")
                    or data[:4] != b"SVR1"):
                raise RuntimeError("damaged developer boot state")
            return struct.unpack_from("<4I", data, 4)

        decision, receipt = record(), record()
    if decision[0] != receipt[0] or not decision[0]:
        raise RuntimeError("workspace identifiers disagree")
    print(f"Decision {decision}, receipt {receipt}", flush=True)
    return decision[1:], receipt[1:]


def install(run, output):
    if b"developer: slot=0" not in output:
        raise RuntimeError("start with a new developer image")
    run("git -C /out/os rev-parse HEAD")
    run("echo persisted-on-stick > marker")
    run("cd /out/os/kernel/src")
    run("/out/local/bin/sed 's/workspace: UUID/workspace: native revision UUID/' workspace.c > updated.c")
    run('grep "native revision" updated.c', b"native revision UUID")
    run("mv updated.c workspace.c")
    run("cd /out/srvros-work")
    run("srvr prepare", b"NATIVE_SDK_READY", 2400)
    run("srvr build", b"SELFHOST_COMPLETE", 5400)
    run("srvr build app Sketch", b"Sketch.app")
    run("echo complete > build-result")
    return "install"


def check_workspace(run):
    run("cat marker", b"persisted-on-stick")
    run("cat build-result", b"complete")
    run("git -C /out/os rev-parse HEAD")
    run("cd /out/os/userspace/apps/desksketch")
    run("srvapp inspect ./Sketch.app", b"Sketch")


def verify(run, output):
    if b"developer: slot=1" not in output or b"workspace: native revision UUID=" not in output:
        raise RuntimeError("did not boot the edited kernel")
    check_workspace(run)


def commit(run, output):
    verify(run, output)
    if b"developer: consumed trial" not in output:
        raise RuntimeError("missing trial receipt")
    return "commit"


def recovery(run, output):
    if b"developer: slot=0" not in output or b"workspace: native revision" in output:
        raise RuntimeError("did not fall back to recovery")
    check_workspace(run)


def damage_kernel(copy):
    # Only on the temporary copy. Locate the kernel via the fixed FAT32
    # directory layout in tools/native_system/usb.h. Leave the GPT, state,
    # recovery and exFAT data alone.
    at = 207*MIB
    with copy.open("r+b") as disk:
        data = at+512*(32+2*832)
        disk.seek(data+3*2048+96)
        entry = disk.read(32)
        if entry[:11] != b"SRVROS  ELF":
            raise RuntimeError("unexpected boot directory layout")
        cluster = (int.from_bytes(entry[20:22], "little") << 16) | int.from_bytes(entry[26:28], "little")
        kernel = data+(cluster-2)*2048
        if not at < kernel < 413*MIB:
            raise RuntimeError("bad kernel extent")
        disk.seek(kernel)
        if disk.read(4) != b"\x7fELF":
            raise RuntimeError("missing kernel ELF")
        disk.seek(kernel)
        disk.write(b"X")


def failure_test(image, logs, kvm):
    class InvalidKernel(Exception):
        pass

    def failed(qmp, wait):
        wait(b"developer: consumed trial", 60)
        wait(b"developer: slot=1", 20)
        wait(b"Unknown kernel executable format", 60)
        raise InvalidKernel()

    with tempfile.TemporaryDirectory(dir=logs) as tmp:
        copy = Path(tmp)/"bad.img"
        shutil.copyfile(image, copy)
        damage_kernel(copy)
        (logs/"bad-kernel").mkdir()
        with tempfile.TemporaryDirectory() as sockets:
            try:
                run_guest("qemu-system-x86_64", None, logs/"bad-kernel", Path(sockets),
                          copy, None, "3072M", usb_boot=True, writable_usb=True, boot_menu=failed,
                          extra_devices=[*(["-accel", "kvm"] if kvm else []), *ovmf_args(),
                                         *rng_devices(), "-nic", "none"])
            except InvalidKernel:
                print("Invalid kernel refused by Limine", flush=True)
            else:
                raise RuntimeError("bad kernel unexpectedly loaded")
        decision, receipt = records(copy)
        if decision != receipt:
            raise RuntimeError("failed trial was not consumed")
        boot(copy, logs/"recovery", recovery, kvm)
        inspect(copy, logs/"recovered.exfat")


def finish(disk, logs, kvm):
    if records(disk) != ((2, 0, 1), (1, 0, 0)):
        raise RuntimeError("missing pending trial")
    failure_test(disk, logs, kvm)
    boot(disk, logs/"trial", commit, kvm)
    if records(disk) != ((3, 1, 0), (2, 0, 1)):
        raise RuntimeError("missing confirmed slot")
    boot(disk, logs/"confirmed", verify, kvm)
    inspect(disk, logs/"confirmed.exfat")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    if not args.image.is_file() or records(args.image) != ((1, 0, 0), (1, 0, 0)):
        parser.error("expected a fresh developer image")
    args.logs.mkdir(parents=True)
    target = args.logs.resolve()/"developer.img"
    shutil.copyfile(args.image, target)
    boot(target, args.logs/"install", install, args.kvm)
    finish(target, args.logs, args.kvm)
    print("Developer USB install, rollback, commit and cold boot passed")
