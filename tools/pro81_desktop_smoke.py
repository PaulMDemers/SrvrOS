#!/usr/bin/env python3
"""Run both Pro deskd sessions from the staged RAM disk using VirtIO VGA.

The separate ehci_trial_smoke boots the actual Pro kernel for platform refusal.
This guest uses the normal kernel to check the attended UI and presentation API.
"""
import argparse
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso, has_fatal_exception
import hardware_boot as boot
from virtio_gpu_present_smoke import ppm


GEOMETRY = rb"deskd: geometry pid=\d+ window=\d+ frame=(\d+),(\d+),(\d+),(\d+)\r?\n"
TEXT_SUBMIT = re.compile(rb"desktools: file-submitted role=text op=1 id=\d+ worker=\d+\r?\n")


def serial_match(pattern, data):
    match = re.search(pattern, data)
    if match:
        return match, match.end()
    # Text may submit its read in the middle of deskd's serial write.
    # Only rejoin a complete geometry record across that exact message.
    # Keep the raw log and advance by the original byte count.
    if pattern == GEOMETRY:
        for event in TEXT_SUBMIT.finditer(data):
            match = re.search(pattern, data[:event.start()] + data[event.end():])
            if match and match.start() < event.start() < match.end():
                return match, match.end() + event.end() - event.start()
    return None


def exercise(vm, serial, ui, logs, output, regular, lid, mark_drag):
    serial.settimeout(.15)
    started = time.monotonic()
    consumed = 0

    def wait(pattern, timeout=25):
        nonlocal consumed
        deadline = time.monotonic()+timeout
        while not (found := serial_match(pattern, output[consumed:])):
            if vm.poll() is not None or time.monotonic() >= deadline:
                raise RuntimeError(f"Missing {pattern!r}. See {logs / 'serial.log'}")
            if not consumed:
                ui.boot_if_menu_stalled(output, time.monotonic()-started)
            try:
                part = serial.recv(32768)
                if not part:
                    raise RuntimeError("Serial disconnected")
                output.extend(part)
            except socket.timeout:
                pass
        match, size = found
        consumed += size
        return match

    def move(x, y):
        ui.mouse(x-cursor[0], y-cursor[1])
        cursor[:] = x, y

    def button(pressed):
        ui.mouse(0, 0, int(pressed))

    def click(x, y):
        move(x, y)
        button(True)
        button(False)

    def screen(name):
        path = logs / f"{name}.ppm"
        ui.call("screendump", {"filename": str(path)})
        width, height, pixels = ppm(path)
        assert (width, height) == (1280, 800)
        return pixels

    wait(rb"virtio-gpu-present: ready", 90)
    wait(rb"srv> ", 60)
    sessions = []
    if lid:
        # No SMC lid in Q35. The actual client must close the presentation
        # lease on refusal, never report a successful sleep from this guest.
        serial.sendall(b"run /fat/bin/deskd --apps --pro81-lid-checklist\n")
        wait(rb"deskd: gfx-present begin")
        wait(rb"deskd: gfx-present end")
        wait(rb"ehci-desktop-lid-ui: regular_cycles=0")
        wait(rb"ehci-desktop-ui: result=INCOMPLETE")
        wait(rb"srv> ")
    for number, flag in enumerate(("present", "reopen"), 1):
        if regular and not lid:
            start = consumed
            serial.sendall(b"run /fat/bin/deskd --apps\n")
            wait(rb"deskd: gfx-present begin")
            wait(rb"desktools: starting role=text")
            time.sleep(1)
            before = screen(f"pass-{number}")
            cursor = [24, 56]
            move(230, 84)
            button(True)
            for _ in range(12):
                ui.call("human-monitor-command", {"command-line": "mouse_move 8 3"})
                cursor[0] += 8
                cursor[1] += 3
                time.sleep(.12)
            button(False)
            time.sleep(.4)
            after = screen(f"moved-{number}")
            assert sum(a != b for a, b in zip(before, after)) > 3000
            click(590, 750)
            wait(rb"desktools: starting role=calculator")
            time.sleep(.6)
            screen(f"apps-{number}")
            for key in ("f10", "end", "ret"):
                ui.call("human-monitor-command", {"command-line": f"sendkey {key}"})
                time.sleep(.3)
            wait(rb"srv> ", 60)
            log = output[start:consumed]
            assert log.count(b"deskd: gfx-present begin") == log.count(b"deskd: gfx-present end") == 1
            assert b"deskd: exited" in log and b"pro81-ui:" not in log
            motion = re.search(rb"desktop-motion: cursor_frames=\d+ drag_frames=([1-9]\d*)", log)
            assert motion, log[-800:]
            sessions.append(motion[0].decode())
            continue
        if lid:
            # Exercise the staged checklist with a drag and return on each
            # lease. The short document has no scroll requirement.
            flag = "reopen"
        serial.sendall(f"run /fat/bin/deskd --pro81-{flag}\n".encode())
        start = consumed
        geometry = wait(GEOMETRY)
        x, y, width, _ = map(int, geometry.groups())
        checklist = boot.EHCI_LID_REGULAR_CHECKLIST if lid else boot.PRO81_PRESENT_CHECKLIST
        wait(f"file-result role=text op=1 status=0 bytes={len(checklist)}".encode())
        time.sleep(.7)
        before = screen(f"pass-{number}")
        cursor = [24, 56]
        if flag == "present":
            click(x+width-56, y+20)
            zoom = wait(rb"maximized=1 frame=(\d+),(\d+),(\d+),(\d+)")
            zx, zy, zw, _ = map(int, zoom.groups())
            click(zx+zw-56, zy+20)
            wait(rb"maximized=0 frame=")
            # Cross the menu while unsnapping. Keep the same grab point
            # when returning to the desktop without a second button press.
            click(x+width-56, y+20)
            wait(rb"maximized=1 frame=")
            move(zx+zw//2, zy+22)
            button(True)
            move(zx+zw//2, zy-18)
            wait(rb"drag-restored identity=\d+ frame=\d+,44,")
            move(640, 180)
            button(False)
            wait(rb"moved identity=\d+ frame=279,158,722,525")
            x, y = 279, 158
            move(x+150, y+170)
            for direction in ("down", "up") * 4:
                for _ in range(24):
                    for down in (True, False):
                        ui.call("input-send-event", {"events": [{"type": "btn", "data": {
                            "button": f"wheel-{direction}", "down": down}}]})
                    time.sleep(.015)
                if b"text-scroll direction=" + direction.encode() not in output[start:consumed]:
                    wait(f"text-scroll direction={direction}".encode())
        move(x+175, y+22)
        button(True)
        for _ in range(50 if number == 1 else 5):
            ui.call("human-monitor-command", {"command-line": "mouse_move 4 1"})
            cursor[0] += 4
            cursor[1] += 1
            time.sleep(.11)
        expected = 2 if flag == "present" else 1
        if mark_drag:
            ui.call("human-monitor-command", {"command-line": "sendkey spc"})
            wait(f"pro81-mark: pass={number} drag={expected} active=1 left=1 ".encode())
            time.sleep(.2)
        button(False)
        wait(f"text-drag completed={expected}".encode())
        if mark_drag:
            ui.call("human-monitor-command", {"command-line": "sendkey spc"})
            wait(f"pro81-mark: pass={number} drag={expected} active=0 left=0 ".encode())
        after = screen(f"moved-{number}")
        assert sum(a != b for a, b in zip(before, after)) > 3000
        click(33, 20)
        click(89, 492)
        wait(rb"srv> ")
        log = output[start:consumed]
        assert log.count(b"deskd: gfx-present begin") == log.count(b"deskd: gfx-present end") == 1
        receipt = re.search(rb"pro81-ui: pass=(\d) result=PASS drags=\d+ drag_frames=(\d+) scroll=(\d+) zoom=(\d+) exit=1 timeout=0", log)
        assert receipt and int(receipt[1]) == (2 if lid else number) and b"deskd: exited" in log
        assert f"pro81-drag: starts={expected} releases={expected} cancels=0 ".encode() in log
        assert f"drags={expected} ".encode() in receipt[0]
        sessions.append(receipt[0].decode())
    assert not has_fatal_exception(output.decode(errors="replace"))
    return sessions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release")
    parser.add_argument("--mark-drag", action="store_true", help="exercise the Space marker during and after capture")
    args = parser.parse_args()
    key = args.release
    if not boot.RELEASE_RE.fullmatch(key):
        parser.error("Expected a release ID")
    source = boot.STAGE / key
    manifest = boot.verify(source, key)
    mode = boot.EHCI_DISPLAY_RE.fullmatch(manifest["config_version"])
    lid = not mode
    if lid:
        mode = boot.EHCI_LID_RE.fullmatch(manifest["config_version"])
        if mode and mode[2] != "-regular":
            parser.error("Expected the regular lid trial")
    if not mode or mode[2] not in ("-desktop", "-regular"):
        parser.error("Expected a Pro desktop image")
    logs = boot.ROOT / "build/review" / f"pro81-desktop-ui-{key}"
    logs.mkdir(parents=True, exist_ok=True)
    result = logs / "result.json"
    result.unlink(missing_ok=True)
    regular = mode[2] == "-regular"
    if args.mark_drag and (regular or lid):
        parser.error("--mark-drag requires --ehci-display-desktop")
    kernel = source / "srvros.elf" if regular else boot.ROOT / "build/kernel/srvros.elf"
    with tempfile.TemporaryDirectory(prefix="pro81-desktop-") as d:
        tmp = Path(d)
        iso = build_iso(str(boot.ROOT), d, 1280, 800, os.environ.copy(),
                        kernel_path=kernel, initramfs_path=source / "initramfs.tar",
                        cmdline="srvros.storage=ram srvros.virtio=on srvros.virtio-gpu=present")
        port = choose_port(30001, 38000)
        cmd = ["qemu-system-x86_64", "-M", "q35", "-m", "768M", "-cdrom", iso, "-boot", "d",
               "-vga", "none", "-device", "virtio-vga", "-device", "virtio-mouse-pci,disable-legacy=on",
               "-nic", "none", "-display", "none", "-monitor", "none", "-no-reboot",
               "-serial", f"tcp:127.0.0.1:{port},server=on,wait=off", "-qmp", f"unix:{tmp / 'qmp'},server=on,wait=off"]
        if os.access("/dev/kvm", os.R_OK | os.W_OK):
            cmd.extend(["-enable-kvm", "-cpu", "host"])
        output = bytearray()
        with (logs / "qemu.log").open("wb") as errors:
            vm = subprocess.Popen(cmd, stdout=errors, stderr=errors)
            try:
                with connect_serial(port, 20) as serial:
                    ui = QMP(tmp / "qmp")
                    try:
                        sessions = exercise(vm, serial, ui, logs, output, regular, lid, args.mark_drag)
                    finally:
                        ui.sock.close()
            finally:
                (logs / "serial.log").write_bytes(output)
                stop_process(vm)
    result.write_text(json.dumps(dict(release=key, status="PASS", backend="virtio",
        initramfs_sha256=boot.digest(source / "initramfs.tar"), kernel_sha256=boot.digest(kernel),
        sessions=sessions, lid_refusal_checked=lid, drag_markers_checked=args.mark_drag), indent=2)+"\n")
    print(result.read_text())


if __name__ == "__main__":
    main()
