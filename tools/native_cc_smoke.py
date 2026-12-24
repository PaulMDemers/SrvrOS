#!/usr/bin/env python3
"""Compile, link, validate and launch a C bundle entirely in a disposable guest."""
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from thread_smoke import has_fatal_exception

ROOT = Path(__file__).resolve().parents[1]
GUEST = "/fat/cc-test"
WORKFLOW = b"""cd /fat/cc-test
cc --version
cc -DANSWER=42 -o probe probe.c answer.c
echo probe-build=$?
./probe
echo probe-run=$?
cc -o probe invalid.c
echo syntax-status=$?
cc -o probe missing.c
echo link-status=$?
./probe
echo preserved=$?
cd /fat/sdk/hello
echo First-build > greeting.txt
make check
echo first-status=$?
cp /fat/cc-test/greeting.txt greeting.txt
make check
echo bundle-status=$?
echo CC_WORKFLOW_DONE
"""
PROBE = b"""#include <stdio.h>
#include <errno.h>
extern int answer(void);
int main(void) {
    errno = answer();
    printf("guest errno=%d\\n", errno);
    return errno == ANSWER ? 0 : 1;
}
"""


def open_terminal(qmp, wait, serial):
    serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
    wait(b"desktools: starting role=text", 45)
    wait(b"deskd: commit", 30)
    qmp.mouse(866, 694)
    qmp.mouse(0, 0, 1)
    qmp.mouse(0, 0, 0)
    wait(b"deskterm: ready", 30)
    time.sleep(1)


def type_line(qmp, text):
    aliases = {" ": "spc", "/": "slash", ".": "dot", "-": "minus", "_": "minus", "=": "equal"}
    for char in text:
        qmp.key(aliases.get(char, char.lower()), char.isupper() or char == "_")
    qmp.key("ret")


def open_window(qmp, wait, serial, evidence):
    open_terminal(qmp, wait, serial)
    type_line(qmp, "srvapp open /fat/sdk/hello/Hello.app")
    wait(b"id=example.hello root=/fat/sdk/hello/Hello.app", 30)
    wait(b"deskd: opened pid=", 30)
    wait(b"deskd: commit", 30)
    time.sleep(.6)
    qmp.call("screendump", {"filename": str(evidence / "hello.ppm")})
    if (evidence / "hello.ppm").read_bytes().count(bytes.fromhex("59dfbe")) < 100:
        raise RuntimeError("Hello window did not paint its accent")


def hello_workflow(qmp, wait, serial, evidence, output):
    serial.sendall(f"run /fat/bin/sh {GUEST}/workflow.sh\n".encode())
    wait(b"CC_WORKFLOW_DONE", 90)
    wait(b"srv> ", 30)
    serial.sendall(b"fsck /fat\n")
    wait(b"exfat-check:", 40)
    wait(b"srv> ", 40)
    for marker in (b"probe-build=0", b"probe-run=0", b"syntax-status=1", b"link-status=1",
                   b"preserved=0", b"first-status=0", b"Bundle resource: First-build",
                   b"Hello (example.hello) 1.0.0",
                   b"Bundle resource: Hello from SrvrOS!", b"bundle-status=0"):
        if marker not in output:
            raise RuntimeError(f"missing guest result: {marker!r}")
    if output.count(b"guest errno=42") != 2:
        raise RuntimeError("compiler failure changed previous output")
    open_window(qmp, wait, serial, evidence)


def _private_console(path):
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        sock = socket.socket(socket.AF_UNIX)
        try:
            sock.connect(str(path))
            return sock
        except (FileNotFoundError, ConnectionRefusedError):
            sock.close()
            time.sleep(.1)
    raise RuntimeError("private serial connection failed")


class MissingFirmwareUSB(RuntimeError):
    """OVMF reached its no-boot-device prompt without starting a loader."""


def firmware_missed_usb(output):
    # Require the complete terminal diagnostic. A missing serial marker,
    # failed loader, guest halt or unavailable data disk is never retried.
    return (b"BdsDxe: No bootable option or device was found." in output and
            re.search(rb'BdsDxe: failed to load Boot[0-9A-Fa-f]{4} "UEFI QEMU QEMU USB HARDDRIVE '
                      rb'[^\r\n]+/USB\([^\r\n]+\): Not Found\r?\n', output) is not None and
            not any(marker in output for marker in
                    (b"BdsDxe: starting ", b"Limine", b"limine:", b"srv> ")))


def run_guest(qemu, disk, evidence, temp, iso, workflow, memory="512M", virtio=False,
              extra_devices=(), boot_menu=None, usb_boot=False, usb_target=None, private_serial=False,
              writable_usb=False):
    if writable_usb and (not usb_boot or not Path(iso).is_file() or Path(iso).is_symlink()):
        raise ValueError("writable USB needs a disposable regular image file")
    arguments = (qemu, disk, evidence, temp, iso, workflow, memory, virtio,
                 extra_devices, boot_menu, usb_boot, usb_target, private_serial, writable_usb)
    try:
        return _run_guest_once(*arguments)
    except MissingFirmwareUSB:
        if not usb_boot or boot_menu or private_serial or usb_target is not None:
            raise
        # Nothing ran on the guest. Keep the original diagnostic and
        # screenshot, then use a fresh firmware snapshot for one last try.
        first = evidence / "firmware-attempt-1"
        first.mkdir()
        for name in ("serial.log", "qemu.log", "failure.ppm"):
            if (evidence / name).exists():
                (evidence / name).rename(first / name)
        print(f"OVMF missed boot USB, retrying once. First attempt saved in {first}",
              file=sys.stderr, flush=True)
    return _run_guest_once(*arguments)


def _run_guest_once(qemu, disk, evidence, temp, iso, workflow, memory, virtio,
                    extra_devices, boot_menu, usb_boot, usb_target, private_serial, writable_usb):
    if private_serial:
        console = f"unix:{temp / 'console'},server=on,wait=off"
    else:
        port = choose_port(30001, 38000)
        console = f"tcp:127.0.0.1:{port},server=on,wait=off"
    qmp_socket = temp / "qmp"
    storage = [] if disk is None else [
        "-drive", f"if=none,id=disk,file={disk},format=raw",
        "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=disk,bus=ahci.0",
    ]
    if storage and virtio:
        storage[2:] = ["-device", "virtio-blk-pci,drive=disk,disable-legacy=on"]
    cdrom = [] if usb_boot else ["-cdrom", iso, "-boot", "d"]
    stick = []
    if usb_boot:
        readonly = "off" if writable_usb else "on"
        stick = ["-drive", f"if=none,id=stick,format=raw,readonly={readonly},file={iso}",
                  "-device", "usb-storage,drive=stick,bus=xhci.0,removable=on,bootindex=1"]
    if usb_target is not None:
        stick.extend(["-drive", f"if=none,id=dest,format=raw,file={usb_target}",
                      "-device", "usb-storage,drive=dest,bus=xhci.0,removable=on"])
    arguments = [
        qemu, "-M", "q35", "-smp", "1", "-m", memory,
        *cdrom, *storage, *extra_devices,
        "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
        *stick,
        "-serial", console,
        "-qmp", f"unix:{qmp_socket},server=on,wait=off",
        "-display", "none", "-monitor", "none", "-no-reboot",
    ]
    output = bytearray()
    offset = 0
    qmp = None
    trace_path = Path(os.devnull) if private_serial else evidence / "serial.log"
    with (evidence / "qemu.log").open("wb") as log, trace_path.open("wb", buffering=0) as trace:
        vm = subprocess.Popen(arguments, stdout=log, stderr=log)
        try:
            with (_private_console(temp/"console") if private_serial else connect_serial(port, 25)) as serial:
                serial.settimeout(.25)
                qmp = QMP(qmp_socket)

                def wait(marker, timeout):
                    nonlocal offset
                    start = time.monotonic()
                    while marker not in output[offset:]:
                        elapsed = time.monotonic() - start
                        if not offset:
                            if usb_boot and firmware_missed_usb(output):
                                raise MissingFirmwareUSB("OVMF did not find the USB boot file")
                            qmp.boot_if_menu_stalled(output, elapsed)
                        if elapsed > timeout or vm.poll() is not None:
                            raise RuntimeError(f"serial marker missing: {marker!r}")
                        try:
                            data = serial.recv(16384)
                        except socket.timeout:
                            continue
                        if not data:
                            raise RuntimeError("serial disconnected")
                        output.extend(data)
                        trace.write(data)
                    offset = output.index(marker, offset) + len(marker)

                if boot_menu:
                    boot_menu(qmp, wait)
                wait(b"srv> ", 120)
                if disk is not None and b"exfat: trying initramfs fallback" in output:
                    raise RuntimeError("developer disk did not mount")
                workflow(qmp, wait, serial, evidence, output)
        except Exception:
            if qmp and not private_serial:
                try:
                    qmp.call("screendump", {"filename": str(evidence / "failure.ppm")})
                except Exception:
                    pass
            raise
        finally:
            if qmp:
                qmp.stream.close()
                qmp.sock.close()
            stop_process(vm)

    if not re.search(rb"exfat-check: mounts=1 files=\d+ clusters=\d+ leaks=0 fat=0 errors=0 ok", output):
        raise RuntimeError("guest fsck failed")
    if has_fatal_exception(output.decode(errors="replace")):
        raise RuntimeError("guest fatal exception")


def main():
    evidence = ROOT / "build/review/native-cc"
    evidence.mkdir(parents=True, exist_ok=True)
    for name in ("hello.ppm", "failure.ppm"):
        (evidence / name).unlink(missing_ok=True)
    disk = evidence / "guest.exfat"
    fixture = ExfatFixture((ROOT / "build/srvros-dev.exfat").read_bytes())
    fixture.add_directory_files("cc-test", {
        "workflow.sh": WORKFLOW,
        "greeting.txt": (ROOT / "examples/hello-bundle/greeting.txt").read_bytes(),
        "answer.c": b"int answer(void) { return ANSWER; }\n", "probe.c": PROBE, "invalid.c": b"int main( {\n",
        "missing.c": b"extern int missing(void); int main(void) { return missing(); }\n",
    })
    disk.write_bytes(fixture.data)
    with tempfile.TemporaryDirectory(prefix="cc-vm-") as temp:
        iso = build_iso(str(ROOT), temp, 1280, 800, os.environ.copy())
        run_guest("qemu-system-x86_64", disk, evidence, Path(temp), iso, hello_workflow)
    image = ExfatFixture(disk.read_bytes())
    contents = "sdk/hello/Hello.app/Contents/"
    for member in ("manifest.json", "resources/greeting.txt"):
        if image.read(contents + member) != (ROOT / "examples/hello-bundle" / Path(member).name).read_bytes():
            raise RuntimeError(f"bundle mismatch: {member}")
    if not image.read(contents + "bin/hello").startswith(b"\x7fELF"):
        raise RuntimeError("missing guest executable")
    print("Native compiler and bundle smoke passed:", evidence)


if __name__ == "__main__":
    main()
