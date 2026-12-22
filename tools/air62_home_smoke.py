#!/usr/bin/env python3
"""Exercise persistent settings, conflict handling and recovery on disposable Q35 storage."""
import argparse
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import tempfile
import time

from air62_diagnostics import decode
from desktop_foundation_smoke import QMP
from displayd_resolution_smoke import build_iso, choose_port, connect_serial
from displayd_frame_smoke import stop_process
from exfat_test_image import ExfatFixture, check_clean_image


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(tmp, evidence, phase, disk, iso):
    port = choose_port(38001, 42000)
    nic = "user,model=e1000,restrict=on" if phase == "network" else "none"
    qmp_path = tmp / f"qmp-{phase}"
    args = ["qemu-system-x86_64", "-M", "q35", "-m", "768", "-cdrom", iso, "-boot", "d",
            "-display", "none", "-monitor", "none", "-nic", nic, "-no-reboot",
            "-qmp", f"unix:{qmp_path},server=on,wait=off",
            "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on",
            "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
            "-drive", f"if=none,id=stick,format=raw,file={disk}",
            "-device", "usb-storage,drive=stick,bus=xhci.0"]
    if phase == "present":
        args += ["-vga", "none", "-device", "virtio-vga,disable-legacy=on"]
    with (evidence / f"{phase}.log").open("wb") as log:
        vm = subprocess.Popen(args, stdout=log, stderr=log)
        qmp = None
        try:
            with connect_serial(port, 20) as serial:
                serial.settimeout(.2)
                qmp = QMP(qmp_path)
                pending = b""

                def wait(marker, seconds=60):
                    nonlocal pending
                    deadline = time.monotonic() + seconds
                    while marker not in pending:
                        require(time.monotonic() < deadline, f"Missing {marker!r}, see {log.name}")
                        try:
                            part = serial.recv(16384)
                        except socket.timeout:
                            continue
                        require(part, "VM serial closed")
                        log.write(part)
                        log.flush()
                        pending += part
                        require(b"deskd: screenshot failed" not in pending, "Screenshot failure")
                    data, pending = pending.split(marker, 1)
                    require(b"exception:" not in data and b"deskd: FAIL" not in data, "Guest failure")
                    return data

                def key(name):
                    qmp.call("human-monitor-command", {"command-line": "sendkey " + name})
                    time.sleep(.35)

                def shot(name):
                    qmp.call("screendump", {"filename": str(evidence / (name + ".ppm"))})

                wait(b"workspace: ready at /work/srvros-work")
                wait(b"srv> ")
                if phase == "network":
                    # Network Utility runs external programs. The automatic
                    # /init gateway check cannot detect a missing executable.
                    for command, marker in (
                        (b"/fat/bin/host --help", b"usage: host [name]"),
                        (b"/fat/bin/ping 10.0.2.2", b"ping: sent=4 received=4 lost=0"),
                    ):
                        serial.sendall(b"run " + command + b"\n")
                        wait(marker, 20)
                        require(b"exited status=0" in wait(b"srv> "), "Network tool failed")
                    serial.sendall(b"reboot\n")
                    require(vm.wait(timeout=30) == 0, "Reboot failed")
                    return
                option = "--air62-home-trial" if phase == "restore" else "--air62-home"
                if phase == "present":
                    option = "--air62-present"
                elif phase == "input":
                    option = "--air62-input"
                serial.sendall(f"run /fat/bin/deskd {option}\n".encode())
                wait(b"air62-home: location=/work/srvros-work preferences=/work/srvros-work/desktop.conf")
                if phase == "present":
                    wait(b"deskd: gfx-present begin")
                    wait(b"air62-home: first-frame")
                    time.sleep(2)
                    shot("present")
                    for _ in range(6):
                        qmp.mouse(35, 20)
                        time.sleep(.12)
                    wait(b"air62-home: sustained frame after 60s", 120)
                    for name in ("f10", "end", "ret"):
                        key(name)
                    wait(b"deskd: gfx-present end", 30)
                elif phase == "input":
                    wait(b"air62-home: first-frame")
                    for _ in range(6):
                        qmp.mouse(25, 15)
                        time.sleep(.12)
                elif phase == "diagnostics":
                    wait(b"air62-home: first-frame")
                    for name in ("f10", "home", "down", "down", "ret"):
                        key(name)
                    wait(b"diagnostics: first frame", 15)
                    time.sleep(1)
                    shot("diagnostics")
                    for name in ("p", "f", "k", "meta_l-alt-left"):
                        key(name)
                    time.sleep(1)
                    shot("diagnostics-small")
                    key("s")
                    wait(b"diagnostics: verified=1", 20)
                    key("k")
                    key("s")
                    wait(b"diagnostics: verified=1", 20)
                elif phase == "malformed":
                    time.sleep(2)
                    for name in ("f10", "end", "ret"):
                        key(name)
                    wait(b"session-ui: phase=canceled reason=preferences")
                    shot("save-refused")
                    for name in ("f10", "end", "up", "ret"):
                        key(name)
                elif phase == "daily":
                    wait(b"air62-home: applied accent=1 cursor=1")
                    wait(b"usb-home-loaded: accent=1 wallpaper=1")
                    time.sleep(2)
                    shot("daily")
                elif phase == "restore":
                    startup = wait(b"air62-home: applied accent=1 cursor=1")
                    if b"desktools: starting role=text" not in startup:
                        wait(b"desktools: starting role=text")
                    time.sleep(2)
                    shot("checklist")
                else:
                    time.sleep(2)
                    key("meta_l-shift-3")
                    wait(b"deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/", 90)

                    pointer = [24, 56]

                    def click(x, y):
                        qmp.mouse(x-pointer[0], y-pointer[1])
                        pointer[:] = [x, y]
                        qmp.mouse(0, 0, 1)
                        qmp.mouse(0, 0, 0)

                    shot("start")
                    click(790, 750)
                    wait(b"desktools: starting role=settings", 20)
                    time.sleep(1)
                    shot("settings")
                    click(233, 371)
                    click(233, 523)
                    click(245, 140)  # Wallpaper tab
                    time.sleep(.5)
                    click(300, 270)  # Second built-in preset
                    time.sleep(.5)
                    shot("edit")
                if phase == "malformed":
                    wait(b"air62-home: preferences=discarded", 20)
                else:
                    if phase != "present":
                        for name in ("f10", "end", "ret"):
                            key(name)
                    wait(b"air62-home: preferences=saved", 30)
                require(b"exited status=0" in wait(b"srv> "), "Desktop did not return normally")
                if phase == "present":
                    serial.sendall(b"run /fat/bin/deskd --air62-reopen\n")
                    wait(b"deskd: gfx-present begin")
                    wait(b"air62-home: first-frame")
                    for _ in range(6):
                        qmp.mouse(25, 15)
                        time.sleep(.12)
                    for name in ("f10", "end", "ret"):
                        key(name)
                    wait(b"air62-home: preferences=saved", 30)
                    require(b"exited status=0" in wait(b"srv> "), "Reopened desktop exit failed")
                serial.sendall(b"workspace unmount\n")
                wait(b"workspace: unmounted")
                wait(b"srv> ")
                if phase == "malformed":
                    serial.sendall(b"run /fat/bin/deskd --air62-home\n")
                    wait(b"prepared USB Home unavailable")
                    wait(b"srv> ")
                    serial.sendall(b"run /fat/bin/deskd --air62-ram\n")
                    wait(b"air62-home: location=/fat/home")
                    wait(b"air62-home: first-frame")
                    for name in ("f10", "end", "ret"):
                        key(name)
                    require(b"exited status=0" in wait(b"srv> "), "Temporary desktop exit failed")
                serial.sendall(b"reboot\n")
                require(vm.wait(timeout=30) == 0, "Reboot failed")
        finally:
            if qmp:
                qmp.stream.close()
                qmp.sock.close()
            stop_process(vm)


def main():
    root = Path(__file__).resolve().parents[1]
    build = root / "build"
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--present", action="store_true", help="exercise sustained compositor handback on VirtIO")
    mode.add_argument("--input", action="store_true", help="exercise the unfenced input loop")
    mode.add_argument("--network", action="store_true", help="exercise the packaged Ping and DNS helpers")
    mode.add_argument("--diagnostics", action="store_true")
    mode.add_argument("--air61", action="store_true",
                        help="exercise the shared USB Home path with the Air6,1 RAM archive")
    args = parser.parse_args()
    air61 = args.air61
    evidence = build / ("review/air61-usb-home" if air61 else "review/air62-home")
    evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="air62-home-", dir="/tmp") as directory:
        tmp = Path(directory)
        volume = tmp / "volume.img"
        with volume.open("xb") as stream:
            stream.truncate(128 * 1024 * 1024)
        subprocess.run(["mkfs.exfat", "-c", "128K", volume], check=True)
        image = ExfatFixture(volume.read_bytes())
        uuid = f"{image.u32(100):08x}"
        image.add_directory_file("srvros-work", ".workspace", f"SRVROS-WORKSPACE-V1 {uuid}\n".encode())
        disk = tmp / "usb.raw"
        mbr = bytearray(512)
        mbr[450] = 7
        struct.pack_into("<II", mbr, 454, 2048, len(image.data)//512)
        mbr[510:] = b"\x55\xaa"
        with disk.open("xb") as stream:
            stream.write(mbr)
            stream.seek(2048*512)
            stream.write(image.data)
        width, height = (1440, 900) if args.present else (1280, 800)
        extra = " srvros.virtio=on srvros.virtio-gpu=present" if args.present else ""
        iso = build_iso(str(root), directory, width, height, os.environ.copy(),
                        kernel_path=build / "kernel/srvros.elf",
                        initramfs_path=build / ("air61-home/initramfs.tar" if air61 else "air62-home-image/initramfs.tar"),
                        cmdline=f"srvros.storage=ram srvros.workspace-volume={uuid}{extra}")
        if args.network:
            run(tmp, evidence, "network", disk, iso)
            volume.write_bytes(disk.read_bytes()[2048*512:])
            check_clean_image(volume)
            print("Air6,2 Home network tools passed")
            return
        if args.input:
            run(tmp, evidence, "input", disk, iso)
            volume.write_bytes(disk.read_bytes()[2048*512:])
            check_clean_image(volume)
            log = (evidence / "input.log").read_bytes()
            require(b"cursor-wait: policy=direct-or-input" in log and b"deskd: gfx-present begin" not in log,
                    "Missing unfenced input path")
            require(re.search(rb"consume-to-final-blit count=[1-9]", log), "No pointer motion")
            print("PASS direct USB Home input, save and exit")
            return
        if args.present:
            run(tmp, evidence, "present", disk, iso)
            volume.write_bytes(disk.read_bytes()[2048*512:])
            check_clean_image(volume)
            log = (evidence / "present.log").read_bytes()
            require(b"deskd: opened pid=" in log and b"gfx-present frame failed" not in log,
                    "No window or presentation failure")
            require(b"cursor-wait: policy=present-or-input" in log, "Unexpected post-present sleep policy")
            for event in (b"deskd: gfx-present begin", b"deskd: gfx-present end",
                          b"cursor-wait: policy=present-or-input", b"air62-home: preferences=saved"):
                require(log.count(event)==2, f"Missing repeated presentation evidence {event}")
            print("PASS USB Home sustained presentation, application launch and handback")
            return
        if args.diagnostics:
            run(tmp, evidence, "diagnostics", disk, iso)
            volume.write_bytes(disk.read_bytes()[2048*512:])
            check_clean_image(volume)
            current = ExfatFixture(volume.read_bytes())
            names = [name for name, _ in current.entries(current.read("srvros-work"))
                     if name.startswith("Air62-")]
            require(len(names) == 2 and all(n.endswith(".txt") for n in names), "Expected two reports")
            reports = [decode(current.read("srvros-work/" + name)) for name in names]
            require({r["snapshot"]["operator.redraw"] for r in reports} == {"skip", "pending"},
                    "Earlier report changed")
            for r in reports:
                fields = r["snapshot"]
                require(fields["ssd"] == "inactive" and fields["operator.scroll"] == "pass" and
                        fields["operator.input"] == "fail" and fields["operator.display"] == "skip" and
                        fields["resized"] and "operator.input" in r["review"] and "no left" in r["review"],
                        f"Bad diagnostic evidence {r}")
            print("PASS menu, diagnostics, resize, independent USB reports and desktop exit")
            return
        # The Air6,1 checklist is injected only at staging. Use the shared
        # USB launcher here, with no Air6,2-specific help asset.
        phases = ("save", "daily") if air61 else ("save", "restore", "daily")
        for phase in phases:
            run(tmp, evidence, phase, disk, iso)
            if phase == "daily":
                require(b"desktools: starting role=text" not in (evidence / "daily.log").read_bytes(),
                        "Daily Home opened the trial checklist")
            with disk.open("rb") as source:
                source.seek(2048*512)
                volume.write_bytes(source.read())
            check_clean_image(volume)
            current = ExfatFixture(volume.read_bytes())
            current.read("srvros-work/Documents")
            prefs = current.read("srvros-work/desktop.conf")
            directory_entries = current.read("srvros-work/Screenshots")
            name, = (name for name, _ in current.entries(directory_entries) if name.endswith(".bmp"))
            capture = current.read("srvros-work/Screenshots/" + name)
            require(capture.startswith(b"BM") and len(capture) > 1000000, "Screenshot missing")
            require(b"wallpaper=1" in prefs.splitlines(), "Wallpaper did not reach USB")
            require(b"theme_accent=1\n" in prefs and b"cursor_icon=1\n" in prefs, "Settings did not reach USB")
            if phase == "save":
                saved = prefs, capture
            else:
                require((prefs, capture) == saved, "Preferences changed after restart")
        # Damage only this temporary fixture. Preserve the malformed bytes
        # through a refused close, explicit discard and a RAM-only session.
        require(saved[0].startswith(b"srvros-desktop-"), "Missing configuration header")
        raw = disk.read_bytes()
        require(raw.count(saved[0]) == 1, "Ambiguous configuration in test image")
        malformed = b"!" + saved[0][1:]
        disk.write_bytes(raw.replace(saved[0], malformed))
        run(tmp, evidence, "malformed", disk, iso)
        volume.write_bytes(disk.read_bytes()[2048*512:])
        check_clean_image(volume)
        require(ExfatFixture(volume.read_bytes()).read("srvros-work/desktop.conf") == malformed,
                "Malformed preferences overwritten")
    print("PASS USB Home save, daily accent and wallpaper restore, damaged settings preserved and RAM recovery")


if __name__ == "__main__":
    main()
