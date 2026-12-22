#!/usr/bin/env python3
"""Optionally bootstrap TinyCC in the guest shell, then build Sketch in Terminal."""
import argparse
from functools import partial
import io
import os
from pathlib import Path
import tempfile
import time

from PIL import Image
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from native_cc_smoke import ROOT, open_terminal, run_guest, type_line

SOURCE = ROOT / "userspace/apps/desksketch"
PROJECT = "sdk/desksketch"
BUNDLE = PROJECT + "/Sketch.app"
INPUTS = ("desksketch.c", "Makefile", "bundle/manifest.json", "bundle/welcome.txt")


# In the disposable guest only, hide each previous toolchain before using
# the next one. The bootstrap compiler needs no runtime file for -c or -r.
BOOTSTRAP = b"""cd /fat/sdk/bootstrap
mv /fat/sdk/runtime.o /fat/sdk/seed.o
echo hide-runtime=$?
make
echo stage-one=$?
mv /fat/bin/cc /fat/bin/seed-cc
echo hide-compiler=$?
mkdir -p stage1
mv cc stage1/cc
mv runtime.o stage1/runtime.o
export CC_PREFIX=/fat/sdk/bootstrap/stage1/
make
echo stage-two=$?
echo BOOTSTRAP_DONE
"""


def sketch_workflow(qmp, wait, serial, evidence, output, bootstrap):
    def shortcut(keys):
        qmp.call("human-monitor-command", {"command-line": "sendkey " + keys})
        time.sleep(.3)

    def shot(name):
        time.sleep(.6)
        ppm = evidence / (name + ".ppm")
        qmp.call("screendump", {"filename": str(ppm)})
        with Image.open(ppm) as frame:
            frame.save(evidence / (name + ".png"))

    compiler = b"/fat/bin/cc entry="
    if bootstrap:
        serial.sendall(b"run /fat/bin/sh /fat/cc-test/bootstrap.sh\n")
        wait(b"BOOTSTRAP_DONE", 900)
        wait(b"srv> ", 30)
        for phase in (b"hide-runtime", b"stage-one", b"hide-compiler", b"stage-two"):
            if phase + b"=0" not in output:
                raise RuntimeError(f"guest bootstrap failed at {phase!r}")
        compiler = b"/fat/sdk/bootstrap/cc entry="

    open_terminal(qmp, wait, serial)
    if bootstrap:
        type_line(qmp, "export CC_PREFIX=/fat/sdk/bootstrap/")
    type_line(qmp, "cd /fat/" + PROJECT)
    type_line(qmp, "make open")
    wait(b"/fat/bin/make entry=", 15)
    wait(compiler, 20)
    wait(compiler, 60)
    wait(b"/fat/bin/srvapp entry=", 45)
    wait(b"/fat/bin/srvapp entry=", 15)
    wait(b"desktop-bundle: launched id=srvros.sketch root=/fat/" + BUNDLE.encode(), 20)
    wait(b"desksketch: loaded bundle welcome resource", 20)
    wait(b"desksketch: starting", 10)
    wait(b"deskd: commit", 15)
    shot("sketch")

    # At 1280x800 the third window's 640x360 canvas starts at (161,293).
    # Draw a terminal prompt with the real Box and Line tools.
    pointer = [890, 750]

    def stroke(x0, y0, x1, y1, revision):
        qmp.mouse(161 + x0 - pointer[0], 293 + y0 - pointer[1])
        qmp.mouse(0, 0, 1)
        qmp.mouse(x1 - x0, y1 - y0, 1)
        qmp.mouse(0, 0, 0)
        pointer[:] = [161 + x1, 293 + y1]
        wait(f"desksketch: stroke revision={revision} ".encode(), 10)

    qmp.key("r")
    wait(b"desksketch: action=32", 10)
    stroke(144, 60, 496, 300, 2)
    qmp.key("l")
    wait(b"desksketch: action=31", 10)
    stroke(144, 100, 496, 100, 3)
    stroke(224, 148, 276, 200, 4)
    stroke(276, 200, 224, 252, 5)
    stroke(308, 252, 400, 252, 6)
    shortcut("ctrl-z")
    wait(b"desksketch: action=5 revision=5", 10)
    shortcut("ctrl-shift-z")
    wait(b"desksketch: action=6 revision=6", 10)
    shot("drawing")
    shortcut("ctrl-s")
    wait(b"desksketch: picker ready mode=2", 20)
    type_line(qmp, "native-sketch.bmp")
    wait(b"desksketch: saved success=1 status=0 revision=6 current=6", 60)
    shortcut("ctrl-w")
    wait(b"desksketch: exited failure=0", 20)
    shot("build")
    # Return to the monitor only after Terminal has released its live shell.
    type_line(qmp, "exit")
    wait(b"deskterm: shell exited status=0", 20)
    shortcut("ctrl-shift-w")
    wait(b"deskterm: exited failure=0", 20)
    shortcut("f10")
    shortcut("end")
    shortcut("ret")
    wait(b"deskd: exited", 60)
    wait(b"srv> ", 20)
    serial.sendall(b"fsck /fat\n")
    wait(b"exfat-check:", 40)
    wait(b"srv> ", 40)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bootstrap", action="store_true")
    bootstrap = parser.parse_args().bootstrap
    evidence = ROOT / "build/review" / ("native-bootstrap" if bootstrap else "native-sketch")
    evidence.mkdir(parents=True, exist_ok=True)
    (evidence / "failure.ppm").unlink(missing_ok=True)
    disk = evidence / "guest.exfat"
    initial = ExfatFixture((ROOT / "build/srvros-dev.exfat").read_bytes())
    if bootstrap:
        initial.add_directory_files("cc-test", {"bootstrap.sh": BOOTSTRAP})
        for name, _ in initial.entries(initial.read("sdk/bootstrap")):
            if name.endswith(".o") or name in ("cc", "stage1"):
                raise RuntimeError("expected clean bootstrap sources")
    disk.write_bytes(initial.data)
    if {n for n, _ in initial.entries(initial.read(PROJECT))} != {"Makefile", "bundle", "desksketch.c"}:
        raise RuntimeError("need a clean source directory")
    for name in INPUTS:
        if initial.read(PROJECT + "/" + name) != (SOURCE / name).read_bytes():
            raise RuntimeError("stale source: " + name)
    installed = initial.read("apps/Sketch.app/Contents/bin/sketch")
    del initial
    with tempfile.TemporaryDirectory(prefix="sketch-vm-") as temp:
        iso = build_iso(str(ROOT), temp, 1280, 800, os.environ.copy())
        run_guest("qemu-system-x86_64", disk, evidence, Path(temp), iso, partial(sketch_workflow, bootstrap=bootstrap))
    image = ExfatFixture(disk.read_bytes())
    if image.read("apps/Sketch.app/Contents/bin/sketch") != installed:
        raise RuntimeError("installed copy changed")
    if bootstrap:
        for name in ("crt.o", "libc.o", "desktop.o", "render.o", "widgets.o",
                     "runtime.o", "libtcc.o", "driver.o", "cc"):
            data = image.read("sdk/bootstrap/" + name)
            if not data.startswith(b"\x7fELF"):
                raise RuntimeError("missing bootstrap output: " + name)
            if name in ("cc", "runtime.o"):
                (evidence / name).write_bytes(data)
                if data != image.read("sdk/bootstrap/stage1/" + name):
                    raise RuntimeError("bootstrap stages differ: " + name)
    obj = image.read(PROJECT + "/desksketch.o")
    if not obj.startswith(b"\x7fELF") or obj[16:20] != b"\x01\0\x3e\0":
        raise RuntimeError("missing guest object")
    for member in ("bin/sketch", "manifest.json", "resources/welcome.txt"):
        data = image.read(BUNDLE + "/Contents/" + member)
        if member == "bin/sketch":
            if not data.startswith(b"\x7fELF") or data[16:20] != b"\x02\0\x3e\0" or data == installed:
                raise RuntimeError("expected a distinct guest-built executable")
        elif data != (SOURCE / "bundle" / Path(member).name).read_bytes():
            raise RuntimeError("bundle mismatch: " + member)
        path = evidence / "Sketch.app/Contents" / member
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        if member == "bin/sketch":
            path.chmod(0o755)
    bitmap = image.read("home/native-sketch.bmp")
    with Image.open(io.BytesIO(bitmap)) as drawing:
        # The default size-3 brush covers a 3x3 square. Include every pixel of
        # the frame, title bar, prompt and restored underscore in the oracle.
        points = {(x, y) for x in range(144, 497) for y in (60, 100, 300)}
        points.update((x, y) for y in range(60, 301) for x in (144, 496))
        points.update((224 + i, y) for i in range(53) for y in (148 + i, 252 - i))
        points.update((x, 252) for x in range(308, 401))
        expected = Image.new("RGB", (640, 360), "white")
        for x, y in points:
            expected.paste((41, 46, 43), (x - 1, y - 1, x + 2, y + 2))
        if drawing.size != expected.size or drawing.convert("RGB").tobytes() != expected.tobytes():
            raise RuntimeError("saved drawing pixels did not match the desktop edits")
    (evidence / "native-sketch.bmp").write_bytes(bitmap)
    print("SrvrApps Sketch guest build, launch, edit and save passed:", evidence)


if __name__ == "__main__":
    main()
