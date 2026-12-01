#!/usr/bin/env python3
"""Exercise release and profile bundles and legacy execution in a disposable VM."""
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from serial_records import desktop_progress_end


PROFILE = "/fat/home/bundle-test"
PROFILE_ID = "12345678-1234-4234-8234-123456789abc"
DOCUMENT = b"/fat/bundle-test/Drawing.BMP"


def drawing_bitmap():
    row = b"\0\0\xff\xff\0\0\0\0"
    pixels = row * 2
    return (struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54) +
            struct.pack("<IiiHHIIiiII", 40, 2, 2, 1, 24, 0, len(pixels), 0, 0, 0, 0) + pixels)


def prepare_disk(root, disk):
    image = ExfatFixture((root / "build/srvros.exfat").read_bytes())
    manifest = json.loads((root / "build/app-bundles/Sketch.app/Contents/manifest.json").read_bytes())
    manifest.update(id="org.example.sketch", name="Installed Sketch")
    first = json.dumps(manifest).encode()
    manifest["version"] = "2.0.0"
    image.add_directory_files("bundle-test", {
        "profile.id": f"srvros-profile-v1\n{PROFILE_ID}\n".encode(),
        "portable.json": b"{}\n",
        "Drawing.BMP": drawing_bitmap(),
        "first.json": first,
        "second.json": json.dumps(manifest).encode(),
        "console.json": json.dumps(manifest | {"id": "org.example.console", "entry": "bin/echo"}).encode(),
        "prepare.sh": f"""export PATH=/fat/bin:/bin
mkdir -p {PROFILE}/Documents {PROFILE}/.config/srvros {PROFILE}/.local/share {PROFILE}/.cache || exit 1
cp /fat/bundle-test/profile.id {PROFILE}/profile.id || exit 1
cp /fat/bundle-test/portable.json {PROFILE}/.config/srvros/portable.json || exit 1
cp -R /fat/apps/Sketch.app /fat/home/User.app || exit 1
mkdir -p /fat/home/Console.app/Contents/bin || exit 1
cp /fat/bundle-test/console.json /fat/home/Console.app/Contents/manifest.json || exit 1
cp /fat/bin/echo /fat/home/Console.app/Contents/bin/echo || exit 1
chmod 755 /fat/home/Console.app/Contents/bin/echo || exit 1
export HOME={PROFILE}
export SRVROS_DESKTOP_HOME={PROFILE}
export SRVROS_PROFILE_ID={PROFILE_ID}
export XDG_CONFIG_HOME={PROFILE}/.config
export XDG_DATA_HOME={PROFILE}/.local/share
export XDG_CACHE_HOME={PROFILE}/.cache
for version in first second; do
    cp /fat/bundle-test/$version.json /fat/home/User.app/Contents/manifest.json || exit 1
    srvapp install /fat/home/User.app || exit 1
done
srvapp inspect org.example.sketch
""".encode(),
    })
    disk.write_bytes(image.data)


def main():
    root = Path(__file__).resolve().parents[1]
    evidence = root / "build/review/desktop-app-bundle"
    evidence.mkdir(parents=True, exist_ok=True)
    port = choose_port(30001, 38000)
    output = bytearray()
    consumed = 0
    with tempfile.TemporaryDirectory(prefix="srvros-app-bundle-") as tmp:
        tmp = Path(tmp)
        disk = tmp / "disk.exfat"
        prepare_disk(root, disk)
        iso = build_iso(str(root), str(tmp), 1280, 800, os.environ.copy())
        command = [
            "qemu-system-x86_64", "-M", "q35", "-m", "512M", "-cdrom", str(iso), "-boot", "d",
            "-drive", f"if=none,id=disk,file={disk},format=raw",
            "-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=disk,bus=ahci.0",
            "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
            "-serial", f"tcp:127.0.0.1:{port},server=on,wait=off",
            "-qmp", f"unix:{tmp/'qmp'},server=on,wait=off",
            "-display", "none", "-monitor", "none", "-no-reboot",
        ]
        with (evidence / "qemu.log").open("wb") as errors, (evidence / "serial.log").open("wb", buffering=0) as trace:
            process = subprocess.Popen(command, stdout=errors, stderr=errors)
            try:
                serial = connect_serial(port, 20)
                serial.settimeout(.2)
                qmp = QMP(tmp / "qmp")

                def wait(*markers, timeout=40):
                    nonlocal consumed
                    started = time.monotonic()
                    while True:
                        positions = [desktop_progress_end(output, marker, consumed) for marker in markers]
                        if all(position is not None for position in positions):
                            consumed = max(positions)
                            return
                        elapsed = time.monotonic() - started
                        if not consumed:
                            qmp.boot_if_menu_stalled(output, elapsed)
                        if elapsed > timeout or process.poll() is not None:
                            qmp.call("screendump", {"filename": str(evidence / "failure.ppm")})
                            raise RuntimeError(f"Missing {markers!r}; see {evidence}")
                        try:
                            data = serial.recv(16384)
                            if not data:
                                raise RuntimeError("Serial disconnected")
                            output.extend(data)
                            trace.write(data)
                        except socket.timeout:
                            pass

                def shortcut(keys):
                    qmp.call("human-monitor-command", {"command-line": f"sendkey {keys}"})
                    time.sleep(.25)

                def type_text(text):
                    aliases = {" ": "spc", "/": "slash", ".": "dot", "-": "minus"}
                    for char in text:
                        qmp.key("dot" if char == ">" else aliases.get(char, char.lower()),
                                char.isupper() or char == ">")

                def search(label):
                    shortcut("meta_l-spc")
                    wait(b"launcher opened")
                    type_text(label)
                    qmp.key("ret")

                def shot(name):
                    time.sleep(.3)
                    qmp.call("screendump", {"filename": str(evidence / f"{name}.ppm")})

                wait(b"srv> ", timeout=100)
                serial.sendall(b"run /fat/bin/srvapp inspect /usr/apps/Sketch.app\n")
                wait(b"Sketch (srvros.sketch) 1.0.0")
                wait(b"srv> ")
                serial.sendall(b"run /fat/bin/srvapp inspect srvros.sketch\n")
                wait(b"/fat/apps/Sketch.app/Contents/bin/sketch", b"srv> ")
                serial.sendall(b"run /fat/bin/cp -R /fat/apps/Sketch.app /fat/home/Relocated.app\n")
                wait(b"exited status=0", timeout=75)
                wait(b"srv> ")
                serial.sendall(b"run /fat/bin/chmod 755 /fat/home/Relocated.app/Contents/bin/sketch\n")
                wait(b"exited status=0", b"srv> ")
                serial.sendall(b"run /fat/bin/srvapp inspect /fat/home/Relocated.app\n")
                wait(b"/fat/home/Relocated.app/Contents/bin/sketch")
                wait(b"srv> ")
                serial.sendall(b"run /fat/bin/sh /fat/bundle-test/prepare.sh\n")
                wait(b"Installed Installed Sketch (org.example.sketch) 1.0.0", timeout=75)
                wait(b"Installed Installed Sketch (org.example.sketch) 2.0.0", timeout=75)
                wait(b"Installed Sketch (org.example.sketch) 2.0.0", b"srv> ")
                serial.sendall(f"run /fat/bin/deskd --profile={PROFILE} --apps-trace\n".encode())
                wait(f"deskd: profile id={PROFILE_ID} home={PROFILE}".encode(),
                     b"desktools: starting role=text", b"deskd: commit")

                search("Sketch new app")
                wait(b"desktop-bundle: launched id=srvros.sketch root=/fat/apps/Sketch.app",
                     b"desksketch: loaded bundle welcome resource", b"deskd: commit")
                shot("sketch")
                # Six built-ins are pinned. The running Sketch occupies the
                # seventh slot in the centered row at 1280 by 800.
                # The desktop starts its pointer at (24, 56).
                qmp.mouse(940 - 24, 750 - 56)
                qmp.mouse(0, 0, 1)
                qmp.mouse(0, 0, 0)
                wait(b"deskd: dock activate application=10")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0")

                search("Files new app")
                wait(b"desktools: starting role=files", b"file-result role=files op=3 status=0")
                shortcut("ctrl-l")
                type_text("/usr/apps")
                qmp.key("ret")
                wait(b"file-result role=files op=3 status=0")
                shot("files")
                type_text("Sketch")
                qmp.key("ret")
                wait(b"desktop-bundle: launched id=srvros.sketch root=/usr/apps/Sketch.app",
                     b"desksketch: loaded bundle welcome resource", b"deskd: commit")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0")

                search("Terminal new app")
                wait(b"deskterm: starting", b"deskd: commit")
                type_text("cd /fat/home")
                qmp.key("ret")
                type_text("srvapp open ./Relocated.app")
                qmp.key("ret")
                wait(b"desktop-bundle: launched id=srvros.sketch root=/fat/home/Relocated.app",
                     b"desksketch: loaded bundle welcome resource", b"deskd: opened pid=")
                shot("relocated")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0", b"deskd: retired pid=")
                type_text("srvapp run ./Console.app -- bundle-args > bundle.log")
                qmp.key("ret")
                wait(b"/fat/home/Console.app/Contents/bin/echo entry=")
                type_text("/bin/echo legacy-path > legacy.log")
                qmp.key("ret")
                wait(b"/bin/echo entry=")
                type_text("exit")
                qmp.key("ret")
                wait(b"deskterm: shell exited status=0")
                shortcut("ctrl-shift-w")
                wait(b"deskterm: exited failure=0")

                search("Installed Sketch")
                wait(f"desktop-bundle: launched id=org.example.sketch root={PROFILE}/".encode(),
                     b"desksketch: loaded bundle welcome resource", b"deskd: commit")
                shot("installed")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0", b"deskd: retired pid=")

                search("Files window")
                wait(b"deskd: launcher window=")
                shortcut("meta_l-alt-left")
                wait(b"deskd: arranged pid=", b"deskd: commit")
                shortcut("ctrl-l")
                type_text("/fat/bundle-test")
                qmp.key("ret")
                wait(b"file-result role=files op=3 status=0")
                type_text("Drawing")

                def choose_document(default):
                    shortcut("ctrl-shift-o")
                    wait(b"document-choices path=" + DOCUMENT + b" candidates=4 default=" + default)

                def expect_document(app):
                    if app == b"desksketch":
                        wait(b"desktop-bundle: launched id=org.example.sketch root=",
                             app + b": loaded path=" + DOCUMENT, b"deskd: commit")
                    else:
                        wait(app + b": loaded path=" + DOCUMENT, b"deskd: commit")
                    shortcut("ctrl-w")
                    wait(app + b": exited failure=0")

                choose_document(b"srvros.preview")
                shot("open-with")
                launches = output.count(b"desktop-bundle: launched id=org.example.sketch")
                shortcut("esc")
                wait(b"deskd: launcher closed")
                if output.count(b"desktop-bundle: launched id=org.example.sketch") != launches:
                    raise RuntimeError("Cancel unexpectedly opened the selected document")

                choose_document(b"srvros.preview")
                for _ in range(3):
                    qmp.key("down")
                qmp.key("ret")
                expect_document(b"desksketch")
                qmp.key("ret")
                expect_document(b"deskview")

                choose_document(b"srvros.preview")
                qmp.key("end")
                qmp.key("ret")
                wait(b"document-default id=org.example.sketch path=" + DOCUMENT)
                expect_document(b"desksketch")
                qmp.key("ret")
                expect_document(b"desksketch")

                choose_document(b"org.example.sketch")
                qmp.key("end")
                qmp.key("ret")
                wait(b"document-default id=system path=" + DOCUMENT)
                expect_document(b"deskview")

                shortcut("f10")
                shortcut("end")
                shortcut("ret")
                wait(b"deskd: exited", timeout=60)
                wait(b"srv> ")
                serial.sendall(b"cat /fat/home/bundle.log\n")
                wait(b"bundle-args", b"srv> ")
                serial.sendall(b"cat /fat/home/legacy.log\n")
                wait(b"legacy-path", b"srv> ")
                serial.sendall(b"run /bin/desksketch\n")
                wait(b"/bin/desksketch entry=", b"srv> ")
                if b"failure=1" in output or b"exception:" in output:
                    raise RuntimeError("Guest failure; see serial.log")
                serial.close()
                qmp.stream.close()
                qmp.sock.close()
            finally:
                stop_process(process)
    print(f"desktop-app-bundle: PASS launch, relocation, profile upgrades, Open With and document defaults. Evidence: {evidence}")


if __name__ == "__main__":
    main()
