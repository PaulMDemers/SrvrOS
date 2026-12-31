#!/usr/bin/env python3
"""Build a live Q35 CD in SrvrOS, then boot its exact bytes without a disk."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import time

from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from native_cc_smoke import ROOT, open_terminal, run_guest, type_line
from native_kernel_smoke import KERNEL_STEPS, MARKER, fsck, verify_objects

EVIDENCE = ROOT/"build/review/native-system"
SOURCE = ROOT/"build/native-system/src"
SCRIPT = KERNEL_STEPS + b"""cd /fat/sdk/system
make
echo system-build=$?
echo SYSTEM_BUILD_DONE
"""


def build(qmp, wait, serial, evidence, output):
    if MARKER in output:
        raise RuntimeError("expected the seed kernel")
    serial.sendall(b"run /fat/bin/sh /fat/system-test/build.sh\n")
    wait(b"SYSTEM_BUILD_DONE", 5400)
    wait(b"srv> ", 30)
    for step in (b"hide-runtime", b"bootstrap", b"hide-seed", b"kernel-build", b"system-build"):
        if step+b"=0" not in output:
            raise RuntimeError(f"guest step failed: {step!r}")
    for prefix, manifest in [(b"CC ", ROOT/"build/native-kernel/src/sources"),
                             (b"USERCC ", SOURCE/"commands")]:
        actual = [line[len(prefix):] for line in output.splitlines() if line.startswith(prefix)]
        if actual != manifest.read_bytes().splitlines():
            raise RuntimeError(f"incomplete guest compilation log for {manifest}")
    if b"ISO complete" not in output:
        raise RuntimeError("no guest image")
    fsck(wait, serial)


def compile_system(qemu):
    EVIDENCE.mkdir(parents=True,exist_ok=True)
    initial = ExfatFixture((ROOT/"build/srvros-system.exfat").read_bytes())
    for tree in ("kernel/obj", "system/bin", "system/obj"):
        if list(initial.entries(initial.read("sdk/"+tree))):
            raise RuntimeError("expected clean "+tree)
    for tree in ("kernel", "system", "bootstrap"):
        for name, _ in initial.entries(initial.read("sdk/"+tree)):
            if name.endswith((".elf",".o",".iso")) or name in ("cc","mkiso","builder","kbuild"):
                raise RuntimeError("unexpected binary "+name)
    initial.add_directory_files("system-test", {"build.sh": SCRIPT})
    logs = EVIDENCE/"build"
    logs.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        disk = Path(temp)/"guest.exfat"
        disk.write_bytes(initial.data)
        del initial
        seed = build_iso(str(ROOT), temp, 1280, 800, os.environ.copy(),
                         cmdline="srvros.log=quiet srvros.virtio=on")
        try:
            run_guest(qemu, disk, logs, Path(temp), seed, build, "1024M", virtio=True)
        finally:
            shutil.move(str(disk), EVIDENCE/disk.name)


def check_image():
    guest = ExfatFixture((EVIDENCE/"guest.exfat").read_bytes())
    verify_objects(guest)
    for path in SOURCE.rglob("*"):
        if path.is_file():
            name = path.relative_to(SOURCE).as_posix()
            if guest.read("sdk/system/"+name) != path.read_bytes():
                raise RuntimeError("changed input "+name)
    image = EVIDENCE/"srvros.iso"
    image.write_bytes(guest.read("sdk/system/srvros.iso"))
    print("Guest ISO SHA-256", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)

    # Independent format readers. Nothing from the host is inserted into the ISO.
    kernel, archive = EVIDENCE/"srvros.elf", EVIDENCE/"initramfs.tar"
    with tempfile.TemporaryDirectory() as temp:
        boot_dir = Path(temp)/"boot"
        subprocess.run(["xorriso", "-osirrox", "on", "-indev", image,
                        "-extract", "/boot", boot_dir], check=True)
        for name in ("limine.conf", "limine-bios.sys", "limine-bios-cd.bin"):
            actual = (boot_dir/"limine"/name).read_bytes()
            expected = guest.read("sdk/system/"+name)
            # The guest fills in the CD boot info table at bytes 8..23.
            if name.endswith(".bin"):
                expected = expected[:8] + actual[8:24] + expected[24:]
            if expected != actual:
                raise RuntimeError("wrong boot asset "+name)
        for path in (kernel, archive):
            path.write_bytes((boot_dir/path.name).read_bytes())
    data = kernel.read_bytes()
    if MARKER not in data or data != guest.read("sdk/kernel/srvros.elf"):
        raise RuntimeError("wrong kernel")
    with tarfile.open(archive, "r:") as tar:
        expected = {"./init":"bin/init", "./sh":"bin/sh", "./README":"initramfs/README",
                    "./etc/motd":"initramfs/etc/motd"}
        if sorted(tar.getnames()) != sorted([*expected, "./srvros.exfat"]):
            raise RuntimeError("wrong initramfs members")
        for name, src in expected.items():
            if tar.extractfile(name).read() != guest.read("sdk/system/"+src):
                raise RuntimeError("wrong tar member "+name)
        live = ExfatFixture(tar.extractfile("./srvros.exfat").read())
    manifest = (SOURCE/"files").read_text().splitlines()
    for pair in manifest:
        src, dst = pair.split(" ")
        path = "sdk/"+src[3:] if src.startswith("../") else "sdk/system/"+src
        installed = live.read(dst)
        if installed != guest.read(path):
            raise RuntimeError("mismatched installed file "+dst)
        if "/bin/" in "/"+dst and not installed.startswith(b"\x7fELF"):
            raise RuntimeError("invalid program "+dst)
    if len(list(live.entries(live.read("apps")))) != 14:
        raise RuntimeError("incomplete app set")
    print("Verified kernel, initramfs and", len(manifest), "installed files", flush=True)
    return image


def app_exit(output, bundle):
    # The client can print its startup line between writes by the desktop.
    # Join only that known interruption. Still require the complete bundle
    # launch and match the parent's exit status to the same child PID.
    # A client write can even land between the CR and LF of the marker.
    log = re.sub(rb"deskterm: starting\r?\n", b"", bytes(output))
    log = log.replace(b"\r\n", b"\n")
    marker = b"desktop-bundle: launched id=srvros." + bundle + b" root=/fat/apps/" + bundle.capitalize() + b".app\n"
    start = log.rfind(marker)
    if start < 0:
        raise RuntimeError(f"missing desktop launch for {bundle!r}")
    record = log[start + len(marker):].split(b"desktop-bundle: launched ", 1)[0]
    child = re.search(rb"desktop-launch: app=\d+ pid=(\d+) ", record)
    if not child:
        raise RuntimeError(f"missing desktop launch PID for {bundle!r}")
    return b"deskd: child-exit pid=" + child[1] + b" status=0 "


def boot(qmp, wait, serial, evidence, output, gcc=False):
    from PIL import Image

    def shortcut(keys):
        qmp.call("human-monitor-command", {"command-line": "sendkey " + keys})
        time.sleep(.4)

    def capture(name):
        time.sleep(1)
        ppm = evidence/(name+".ppm")
        qmp.call("screendump", {"filename": str(ppm)})
        with Image.open(ppm) as frame:
            frame.save(evidence/(name+".png"))
        ppm.unlink()

    kernel = b"srvros: native GCC 14 kernel" if gcc else MARKER
    init = b"init: guest-built GCC system" if gcc else b"init: guest-built system"
    for text in (kernel, init, b"init: startup complete",
                 b"storage: writable RAM system volume", b"srvros: boot complete"):
        if text not in output:
            raise RuntimeError(f"missing boot marker {text!r}")
    serial.sendall(b"run /fat/bin/cat /fat/var/log/init.log\n")
    wait(b"init-script-ok", 30)
    wait(b"init: /fat/etc/init.sh status 0", 30)
    wait(b"srv> ", 30)
    serial.sendall(b"run /fat/bin/ps\n")
    wait(b"svscan", 30)
    wait(b"srv> ", 30)
    serial.sendall(b"run /fat/bin/sh\n")
    wait(b"srvsh ready", 30)
    wait(b" $ ", 30)
    serial.sendall(b"echo '#include <stdio.h>' > /fat/tmp/check.c\n")
    wait(b" $ ", 30)
    serial.sendall(b"echo 'int main(void) { puts(__FILE__); return 0; }' >> /fat/tmp/check.c\n")
    wait(b" $ ", 30)
    cc = b"/out/sdk/stage2/gcc" if gcc else b"/fat/bin/cc"
    serial.sendall(cc + b" -o /fat/tmp/check /fat/tmp/check.c\n")
    wait(cc + b" entry=", 30)
    wait(b"exited status=0", 60)
    wait(b" $ ", 30)
    serial.sendall(b"/fat/tmp/check\n")
    wait(b"/fat/tmp/check entry=", 30)
    wait(b"/fat/tmp/check.c", 30)
    wait(b"exited status=0", 30)
    wait(b" $ ", 30)
    serial.sendall(b"exit\n")
    wait(b"srv> ", 30)
    open_terminal(qmp, wait, serial)
    type_line(qmp, "uname -a")
    wait(b"/fat/bin/uname entry=", 30)
    wait(b"exited status=0", 30)
    type_line(qmp, "ls /fat/apps")
    wait(b"/fat/bin/ls entry=", 30)
    wait(b"exited status=0", 30)
    capture("terminal")
    terminal_exit = app_exit(output, b"terminal")
    type_line(qmp, "srvapp open /fat/apps/Sketch.app")
    wait(b"desktop-bundle: launched id=srvros.sketch root=/fat/apps/Sketch.app", 30)
    wait(b"desksketch: loaded bundle welcome resource", 30)
    wait(b"deskd: commit", 30)
    capture("sketch")
    sketch_exit = app_exit(output, b"sketch")
    shortcut("ctrl-w")
    wait(sketch_exit, 30)
    type_line(qmp, "exit")
    wait(b"deskterm: shell exited status=0", 30)
    shortcut("ctrl-shift-w")
    wait(terminal_exit, 30)
    shortcut("f10")
    shortcut("end")
    shortcut("ret")
    wait(b"deskd: exited", 60)
    wait(b"srv> ", 30)
    fsck(wait, serial)


def verify(qemu):
    iso = check_image()
    logs = EVIDENCE/"boot"
    logs.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        run_guest(qemu, None, logs, Path(temp), iso, boot, "1024M")
    print("Guest system build and diskless boot passed", EVIDENCE)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    compile_system(args.qemu)
    verify(args.qemu)
