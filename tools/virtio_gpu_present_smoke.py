#!/usr/bin/env python3
"""Exercise primary VirtIO VGA presentation and desktop-owner recovery in QEMU."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso, has_fatal_exception
from virtio_gpu_probe_smoke import provenance


def ppm(path, min_colors=16, min_height=480):
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    if not header:
        raise AssertionError(f"invalid framebuffer screenshot: {path}")
    width, height = map(int, header.groups()); pixels = data[header.end():]
    if width < 640 or height < min_height or len(pixels) != width*height*3:
        raise AssertionError(f"invalid framebuffer dimensions: {path}")
    if len({pixels[i:i+3] for i in range(0, len(pixels), 3)}) < min_colors:
        raise AssertionError(f"blank framebuffer screenshot: {path}")
    return width, height, pixels


def supervisor_pid(output):
    """Read the shell's launch receipt, even if the new process ran mid-line."""
    receipt = rb"bg: started pid=(\d+) /fat/bin/deskd\r?\n"
    match = re.search(receipt, output)
    if match:
        return match[1]
    # Only splice out a complete entry record for this same deskd process.
    entry = re.search(rb"bg: entering pid=(\d+) /fat/bin/deskd entry=0x[0-9a-f]{16} "
                      rb"stack=0x[0-9a-f]{16}\r?\n", output)
    if entry:
        match = re.search(receipt, output[:entry.start()] + output[entry.end():])
        if match and match[1] == entry[1]:
            return match[1]
    raise AssertionError("background supervisor PID missing")


def stop_receipt(output, supervisor):
    # Independent serial writers can interrupt the shell mid-word. Remove
    # only complete, successful teardown records from this stop interval.
    messages = (rb"(?:bg: pid=" + re.escape(supervisor) + rb" exited status=\d+|"
                rb"virtio-gpu-present: frames=\d+ skipped=\d+ copied_bytes=\d+ "
                rb"transferred_bytes=\d+ reset=ok)\r?\n")
    return b"kill: requested process stop" in re.sub(messages, b"", output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--boot-wait", type=int, default=100)
    parser.add_argument("--kernel", type=Path, help="stage this kernel in the disposable test ISO")
    parser.add_argument("--disk", type=Path, help="copy this exFAT image into the test guest")
    layouts = parser.add_mutually_exclusive_group()
    layouts.add_argument("--extend", action="store_true", help="test idle hotplug and a three-display layout")
    layouts.add_argument("--mirror", action="store_true", help="exercise two outputs on a private QEMU D-Bus display")
    args = parser.parse_args()
    mode = "extend" if args.extend else "mirror" if args.mirror else "present"
    multi = args.mirror or args.extend
    if multi and not os.environ.get("SRVROS_MIRROR_SESSION"):
        os.execvp("dbus-run-session", ["dbus-run-session", "--", "env", "SRVROS_MIRROR_SESSION=1",
                                      sys.executable, *sys.argv])
    if not 10 <= args.boot_wait <= 180:
        parser.error("--boot-wait must be between 10 and 180")
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review" / f"virtio-gpu-{mode}"
    out.mkdir(parents=True, exist_ok=True)
    (out / "result.json").unlink(missing_ok=True)
    metadata = provenance(root, args.kernel, args.disk)
    output = bytearray(); consumed = 0
    with tempfile.TemporaryDirectory(prefix="srvros-virtio-present-") as directory:
        tmp = Path(directory); disk = tmp / "disk.exfat"
        shutil.copyfile(args.disk or root / "build/srvros.exfat", disk)
        options = f"srvros.virtio-gpu={mode}"
        if args.extend:
            options += " srvros.virtio-layout=0,0,640,800:640,0,640,800:0,800,640,480"
        iso = build_iso(str(root), str(tmp), 1280, 800, os.environ.copy(), kernel_path=args.kernel,
                        cmdline=options)
        port = choose_port(30001, 38000)
        command = ["qemu-system-x86_64", "-M", "q35", "-m", "512M", "-cdrom", iso, "-boot", "d",
                   "-vga", "none", "-device", "virtio-vga", "-drive", f"if=none,id=disk,file={disk},format=raw",
                   "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=disk,bus=ahci.0",
                   "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
                   "-serial", f"tcp:127.0.0.1:{port},server=on,wait=off",
                   "-qmp", f"unix:{tmp / 'qmp'},server=on,wait=off", "-display", "none", "-monitor", "none", "-no-reboot"]
        if multi:
            command[command.index("virtio-vga")] = f"virtio-vga,id=vgpu,max_outputs={3 if args.extend else 2}"
            command[command.index("-display") + 1] = "dbus"
        if (args.kernel or multi) and os.access("/dev/kvm", os.W_OK):
            command.extend(["-enable-kvm", "-cpu", "host"])
        (out / "command.json").write_text(json.dumps(command, indent=2)+"\n")
        serial = qmp = process = None
        with (out / "qemu.log").open("wb") as errors:
            try:
                process = subprocess.Popen(command, stdout=errors, stderr=errors)
                serial = connect_serial(port, 20); serial.settimeout(.2); qmp = QMP(tmp / "qmp")
                started = time.monotonic()

                def wait(marker, timeout=40, boot=False):
                    nonlocal consumed
                    deadline = time.monotonic()+timeout
                    while marker not in output[consumed:]:
                        if process.poll() is not None or time.monotonic()>deadline:
                            raise RuntimeError(f"missing {marker!r}; see {out / 'serial.log'}")
                        if boot: qmp.boot_if_menu_stalled(output, time.monotonic()-started)
                        try:
                            chunk = serial.recv(16384)
                            if not chunk: raise RuntimeError("serial disconnected")
                            output.extend(chunk)
                        except socket.timeout: pass
                    consumed = output.index(marker, consumed)+len(marker)

                def wait_since(marker, start_at, timeout=40):
                    deadline = time.monotonic()+timeout
                    while marker not in output[start_at:]:
                        if process.poll() is not None or time.monotonic()>deadline:
                            raise RuntimeError(f"missing {marker!r} after session start; see {out / 'serial.log'}")
                        try:
                            chunk = serial.recv(16384)
                            if not chunk: raise RuntimeError("serial disconnected")
                            output.extend(chunk)
                        except socket.timeout: pass

                def shortcut(keys):
                    qmp.call("human-monitor-command", {"command-line": f"sendkey {keys}"});time.sleep(.3)

                def shot(name, min_colors=16, delay=.5):
                    time.sleep(delay); path = out / f"{name}.ppm"
                    qmp.call("screendump", {"filename": str(path)})
                    image = ppm(path, min_colors)
                    if multi and name.startswith("desktop-"):
                        secondary = out / f"{name}-secondary.ppm"
                        qmp.call("screendump", {"filename": str(secondary), "device": "vgpu", "head": 1})
                        other = ppm(secondary, min_colors)
                        if args.extend:
                            if image[:2] != (640, 800) or other[:2] != (640, 800) or image[2] == other[2]:
                                raise AssertionError(f"expected distinct adjacent displays at {name}")
                            return image
                        # Consecutive captures can straddle a cursor blink.
                        if image[:2] != other[:2] or sum(a != b for a, b in zip(image[2], other[2])) > 3000:
                            raise AssertionError(f"second scanout differs at {name}")
                    return image

                wait(b"virtio-gpu-present: ready", args.boot_wait, boot=True)
                wait(b"srv> ", args.boot_wait, boot=True)
                def set_geometry(slot, x, y, width, height):
                    geometry = ["310", "190", str(x), str(y), str(width), str(height)] if width else ["0"] * 6
                    subprocess.run(["gdbus", "call", "--session", "--dest", "org.qemu",
                                    "--object-path", f"/org/qemu/Display1/Console_{slot}",
                                    "--method", "org.qemu.Display1.Console.SetUIInfo",
                                    *geometry], check=True, timeout=5, stdout=subprocess.DEVNULL)

                def set_secondary(connected):
                    width = 640 if args.extend else 1280
                    set_geometry(1, width, 0, width if connected else 0, 800)
                    time.sleep(1)

                if args.extend:
                    set_secondary(True)
                first_start=len(output)
                serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                wait(b"deskd: ready;");wait(b"deskd: commit")
                wait_since(b"deskd: gfx-present begin", first_start)
                if args.mirror:
                    # No synthetic input to induce a refresh.
                    set_secondary(True)
                w, h, before = shot("desktop-before-drag")
                if args.mirror:
                    set_secondary(False)
                # The first Text title bar begins at (32,64); drag it with capture.
                qmp.mouse(180-24, 80-56);qmp.mouse(0,0,1);qmp.mouse(1099 if args.extend else 120,70,1);qmp.mouse(0,0,0)
                if args.extend:
                    wait(b"deskd: snapped identity=")
                    wait(b"frame=964,52,308,668")
                wait(b"deskd: moved identity=")
                if args.mirror:
                    set_secondary(True)
                w2, h2, after = shot("desktop-after-drag")
                if (w,h)!=(w2,h2) or sum(a!=b for a,b in zip(before,after))<3000:
                    raise AssertionError("drag did not visibly update the presented framebuffer")
                if args.extend:
                    # Leave the pointer and keyboard untouched across both events.
                    set_secondary(False)
                    wait(b"deskd: display outputs=1", timeout=8)
                    if shot("unplugged")[:2] != (1280, 800):
                        raise AssertionError("unplug did not restore full primary")
                    set_secondary(True)
                    wait(b"deskd: display outputs=2", timeout=8)
                    shot("desktop-reconnected")
                    set_geometry(2, 0, 800, 640, 480)
                    wait(b"deskd: display outputs=3", timeout=8)
                    time.sleep(.5)
                    for slot, expected in enumerate([(640, 500), (640, 500), (640, 300)]):
                        path = out / f"layout-{slot}.ppm"
                        qmp.call("screendump", {"filename": str(path), "device": "vgpu", "head": slot})
                        size = ppm(path, min_height=300)[:2]
                        if size != expected:
                            raise AssertionError(f"head {slot}: got {size}, expected {expected}")
                    set_geometry(2, 0, 0, 0, 0)
                    wait(b"deskd: display outputs=2", timeout=8)
                    shot("desktop-restored")
                shortcut("f10");shortcut("end");shortcut("ret")
                wait(b"deskd: gfx-present end");wait(b"deskd: exited");wait(b"srv> ")
                serial.sendall(b"run /fat/bin/guifail --console-muted\n")
                wait(b"guifail: console-muted=0");wait(b"srv> ");shot("console-after-exit", min_colors=2)
                if multi:
                    decoded = bytes(output).decode(errors="replace")
                    if not re.search(r"virtio-gpu-present: frames=\d+ .* reset=ok", decoded):
                        raise AssertionError("missing verified GPU reset")
                    if has_fatal_exception(decoded) or re.search(r"\b(?:FAIL|PANIC)\b", decoded) or "gfx-present frame failed" in decoded:
                        raise AssertionError("guest failure; see serial.log")
                    (out / "result.json").write_text(json.dumps({"status":"PASS", "heads":3 if args.extend else 2,
                        "checks":["extended snap, idle reconnect and L-shaped layout" if args.extend else "live mirror reconnect",
                                  "drag updates on both displays", "console restore"],
                        "provenance":metadata}, indent=2)+"\n")
                    print(f"virtio-gpu-{mode}: PASS live outputs and recovery; evidence: {out}")
                    return
                # The existing study supplies deterministic scrolling and exits itself.
                scroll_start=len(output)
                serial.sendall(b"run /fat/bin/deskd --scroll-smoke\n")
                wait(b"deskd: ready;");wait(b"deskclient: scroll=120");wait(b"deskclient: scroll=96")
                wait_since(b"deskd: gfx-present begin", scroll_start)
                if b"deskd: gfx-present end" in output[scroll_start:]:
                    raise AssertionError("scroll session exited before its screenshot")
                shot("desktop-after-scroll", delay=.1)
                wait(b"deskd: gfx-present end");wait(b"deskd: exited");wait(b"srv> ")
                # Exercise both halves of the session architecture: the GUI
                # root dies with its supervisor alive, then the supervisor dies
                # while its root still owns the presenter. Each must restore the
                # console through actual teardown before reacquisition.
                killed_sessions=[]
                for victim in ("compositor", "supervisor"):
                    crash_start=len(output)
                    serial.sendall(b"bg /fat/bin/deskd\n")
                    wait_since(b"session: phase=started", crash_start)
                    wait(b"deskd: ready;");wait_since(b"deskd: gfx-present begin", crash_start)
                    supervisor=supervisor_pid(bytes(output[crash_start:]))
                    root=re.search(rb"session: phase=started token=(\d+) pid=(\d+)", bytes(output[crash_start:]))
                    if not root or root[2]==supervisor:
                        raise AssertionError("distinct scoped compositor PID missing")
                    pid=root[2] if victim=="compositor" else supervisor
                    time.sleep(1)
                    probe_start=len(output)
                    if victim=="supervisor":
                        # Establish a real muted observation before revoking
                        # its owner, so this also exercises the waiting path.
                        serial.sendall(b'run /fat/bin/sh -c "/fat/bin/guifail --console-unmuted-wait &"\n')
                        wait_since(b"guifail: console-recovery waiting",probe_start)
                    stop_start=len(output)
                    serial.sendall(b"kill "+pid+b"\n")
                    wait_since(b"bg: pid="+supervisor+b" exited status=", stop_start)
                    # A dead supervisor revokes its tree asynchronously. Its
                    # reap receipt is not the compositor's retirement receipt.
                    # Query the real mute state without forcing restoration.
                    if victim=="compositor":
                        probe_start=len(output)
                        serial.sendall(b"run /fat/bin/guifail --console-unmuted-wait\n")
                    wait_since(b"guifail: console-muted=0",probe_start)
                    wait_since(b"guifail: console-recovery ticks=",probe_start)
                    serial.sendall(b"echo virtio-present-console-ok\n")
                    wait(b"\nvirtio-present-console-ok\r\n");wait(b"srv> ")
                    if not stop_receipt(output[stop_start:consumed], supervisor):
                        raise AssertionError("missing process stop confirmation")
                    recovery=re.search(rb"guifail: console-recovery ticks=(\d+) polls=(\d+)",bytes(output[probe_start:]))
                    if not recovery or int(recovery[1])>200 or not 1<=int(recovery[2])<=201:
                        raise AssertionError("missing bounded console recovery measurement")
                    if victim=="supervisor" and int(recovery[2])<2:
                        raise AssertionError("supervisor recovery did not exercise a live wait")
                    shot("console-after-kill-"+victim, min_colors=2)
                    killed_sessions.append({"victim":victim,"supervisor":int(supervisor),
                                            "compositor":int(root[2]),"console_muted":False,"recovery_limit_ticks":200,
                                            "recovery_ticks":int(recovery[1]),"recovery_polls":int(recovery[2])})
                restart_start=len(output)
                serial.sendall(b"run /fat/bin/deskd --smoke\n")
                wait(b"deskd: ready;");wait_since(b"deskd: gfx-present begin", restart_start)
                wait(b"deskd: gfx-present end");wait(b"deskd: exited",60);wait(b"srv> ")
                restarted=bytes(output[restart_start:])
                metrics=re.search(rb"deskd: exited frames=(\d+)", restarted)
                if not metrics or int(metrics.group(1))<1:
                    raise AssertionError("restarted desktop did not present a frame")
                decoded = bytes(output).decode(errors="replace")
                if has_fatal_exception(decoded) or re.search(r"\b(?:FAIL|PANIC)\b", decoded) or "gfx-present frame failed" in decoded:
                    raise AssertionError("guest failure; see serial.log")
                ends = re.findall(r"deskd: exited frames=(\d+)", decoded)
                if bytes(output).count(b"deskd: gfx-present begin") != 5:
                    raise AssertionError("expected five separate presenter acquisitions")
                if len(ends)<3 or int(ends[0])<2:
                    raise AssertionError(f"missing repeated presented frames: {ends}")
                (out / "result.json").write_text(json.dumps({"status":"PASS", "frame_counts":ends,
                    "checks":["glass desktop", "drag updates", "scroll", "normal console restore", "compositor termination", "supervisor termination", "reacquisition"],
                    "killed_sessions":killed_sessions, "provenance":metadata}, indent=2)+"\n")
            except BaseException:
                if qmp and process and process.poll() is None:
                    try: qmp.call("screendump", {"filename": str(out / "failure.ppm")})
                    except Exception: pass
                raise
            finally:
                (out / "serial.log").write_bytes(output)
                if serial: serial.close()
                if qmp: qmp.stream.close();qmp.sock.close()
                if process: stop_process(process)
    print(f"virtio-gpu-present: PASS primary scanout, desktop and recovery; evidence: {out}")


if __name__ == "__main__":
    main()
