#!/usr/bin/env python3
"""Exercise app bundles, legacy execution, and signed packages in a disposable VM."""
import json
import os
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import choose_port, connect_serial, stop_process
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture
from serial_records import APP_STARTUP_TRACE, desktop_progress_end


PROFILE = "/fat/home/bundle-test"
PROFILE_ID = "12345678-1234-4234-8234-123456789abc"
DOCUMENT = b"/fat/bundle-test/Drawing.BMP"
TEXT_SAMPLE = b"Bundle document"


def drawing_bitmap():
    row = b"\0\0\xff\xff\0\0\0\0"
    pixels = row * 2
    return (struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54) +
            struct.pack("<IiiHHIIiiII", 40, 2, 2, 1, 24, 0, len(pixels), 0, 0, 0, 0) + pixels)


def package_fixture(root, scratch, sleep_image, *, first_two=False):
    package_id = "org.example.sketch-package"
    bundle_id = "org.example.packaged-sketch"
    payload = scratch / "payload"
    bundle = payload / "apps/Sketch.app"
    shutil.copytree(root / "build/app-bundles/Sketch.app", bundle)
    manifest_path = bundle / "Contents/manifest.json"
    manifest = json.loads(manifest_path.read_bytes())
    manifest.update(id=bundle_id, name="Packaged Sketch", documents=[])
    (bundle / "Contents/bin/sketch").chmod(0o755)
    recipe = scratch / "recipe.json"
    metadata = {
        "id": package_id, "name": "Packaged Sketch", "version": "1.0.0", "revision": 1,
        "platform": "x86_64-srvros", "abi": "srvros-static-1", "scope": "profile", "requires": [],
        "applications": [{"id": bundle_id, "path": "apps/Sketch.app"}],
    }
    key = scratch / "publisher.pem"
    subprocess.run(["openssl", "genpkey", "-algorithm", "Ed25519", "-out", key], check=True)
    der = subprocess.check_output(["openssl", "pkey", "-in", key, "-pubout", "-outform", "DER"])
    files = {"publisher.hex": (der[-32:].hex() + "\n").encode()}
    releases = (("install.srvpkg", "1.0.0"), ("upgrade.srvpkg", "2.0.0"),
                ("interrupt.srvpkg", "3.0.0"))
    for filename, version in releases:
        if first_two and version == "3.0.0":
            return files
        if version == "3.0.0":
            # The first file appears before the resource directory is staged.
            # Use many separate writes so the watcher can interrupt staging
            # even when enumerating a larger release image.
            (bundle / "Contents/z-stage-witness").write_bytes(b"staging\n")
            resources = bundle / "Contents/zz-assets"
            resources.mkdir()
            for part in range(240):
                with (resources / f"part-{part:03d}").open("wb") as resource:
                    resource.truncate(128 << 10)
        manifest_path.write_text(json.dumps(manifest | {"version": version}))
        recipe.write_text(json.dumps(metadata | {"version": version}))
        archive = scratch / filename
        subprocess.run([sys.executable, root / "tools/srvpkg.py", "pack", recipe, payload,
                        "-o", archive, "--sign-key", key], check=True, capture_output=True)
        files[filename] = archive.read_bytes()
    live_package, live_app = "org.example.sleep-package", "org.example.package-sleep"
    live_payload = scratch / "live-payload"
    live_bundle = live_payload / "apps/Sleep.app/Contents"
    live_bin = live_bundle / "bin/sleep"
    live_bin.parent.mkdir(parents=True)
    live_bin.write_bytes(sleep_image)
    live_bin.chmod(0o755)
    for version in (1, 2, 3):
        release = f"{version}.0.0"
        (live_bundle / "manifest.json").write_text(json.dumps(manifest | {
            "id": live_app, "name": "Package Sleep", "version": release, "entry": "bin/sleep",
        }))
        recipe.write_text(json.dumps(metadata | {
            "id": live_package, "name": "Package Sleep", "version": release,
            "applications": [{"id": live_app, "path": "apps/Sleep.app"}],
        }))
        archive = scratch / f"retain-{version}.srvpkg"
        subprocess.run([sys.executable, root / "tools/srvpkg.py", "pack", recipe, live_payload,
                        "-o", archive, "--sign-key", key], check=True, capture_output=True)
        files[archive.name] = archive.read_bytes()

    store = f"{PROFILE}/.local/share/srvros/apps/{bundle_id}"
    files["upgrade.sh"] = f"""export PATH=/fat/bin:/bin
export HOME={PROFILE}
export SRVROS_DESKTOP_HOME={PROFILE}
export SRVROS_PROFILE_ID={PROFILE_ID}
export XDG_CONFIG_HOME={PROFILE}/.config
export XDG_DATA_HOME={PROFILE}/.local/share
export XDG_CACHE_HOME={PROFILE}/.cache
srvapp inspect {bundle_id} || exit 1
srvpkg install /fat/package-test/upgrade.srvpkg || exit 1
srvapp inspect {bundle_id} || exit 1
if srvpkg install /fat/package-test/install.srvpkg; then exit 1; fi
srvpkg install /fat/package-test/interrupt.srvpkg &
installer=$!
caught=no
attempt=0
while test "$attempt" -lt 160; do
    if find {store} -name z-stage-witness | sh -c 'read witness && kill -9 "$1"' watcher "$installer"; then
        caught=yes
        break
    fi
    attempt=$((attempt + 1))
done
test "$caught" = yes || exit 1
wait $installer
status=$?
test "$status" -eq 137 || exit 1
echo package-stage-interrupted
srvapp inspect {bundle_id} || exit 1
srvpkg list || exit 1
srvpkg rollback {package_id} || exit 1
srvapp inspect {bundle_id} || exit 1
srvpkg rollback {package_id} || exit 1
srvpkg clean || exit 1
srvpkg remove {package_id} || exit 1
if srvapp inspect {bundle_id}; then exit 1; fi
srvpkg clean || exit 1
echo package-removal-verified

srvpkg install /fat/package-test/retain-1.srvpkg || exit 1
old_entry=$(srvapp inspect {live_app} | tail -n 1)
srvapp run {live_app} -- 120 &
old_pid=$!
sleep 1
srvpkg install /fat/package-test/retain-2.srvpkg || exit 1
srvpkg install /fat/package-test/retain-3.srvpkg || exit 1
srvpkg clean || exit 1
test -f "$old_entry" || exit 1
kill -9 "$old_pid" || exit 1
wait $old_pid
status=$?
test "$status" -eq 137 || exit 1
srvpkg clean || exit 1
if test -f "$old_entry"; then exit 1; fi
echo package-live-cleanup-verified
""".encode()
    return files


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
        "PlainNote": TEXT_SAMPLE,
        "first.json": first,
        "second.json": json.dumps(manifest).encode(),
        "console.json": json.dumps(manifest | {"id": "org.example.console", "entry": "bin/echo"}).encode(),
        "prepare.sh": f"""export PATH=/fat/bin:/bin
mkdir -p {PROFILE}/Documents {PROFILE}/.config/srvros {PROFILE}/.local/share {PROFILE}/.cache || exit 1
cp /fat/bundle-test/profile.id {PROFILE}/profile.id || exit 1
cp /fat/bundle-test/portable.json {PROFILE}/.config/srvros/portable.json || exit 1
cp -R /fat/apps/Sketch.app /fat/home/User.app || exit 1
cp -R /fat/apps/Text.app /fat/home/TextCopy.app || exit 1
chmod 755 /fat/home/TextCopy.app/Contents/bin/text || exit 1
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
srvapp inspect org.example.sketch || exit 1
if srvpkg verify /fat/package-test/install.srvpkg; then exit 1; fi
srvpkg trust /fat/package-test/publisher.hex "Smoke Publisher" || exit 1
srvpkg verify /fat/package-test/install.srvpkg || exit 1
""".encode(),
    })
    image.add_directory_files("package-test", package_fixture(root, disk.parent, image.read("bin/sleep")))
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
                        positions = [desktop_progress_end(output, marker, consumed, app_startup=True) for marker in markers]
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
                serial.sendall(b"run /fat/bin/srvapp inspect /usr/apps/Text.app\n")
                wait(b"Text (srvros.text) 1.0.0", b"/usr/apps/Text.app/Contents/bin/text", b"srv> ")
                serial.sendall(b"run /fat/bin/srvapp inspect srvros.text\n")
                wait(b"/fat/apps/Text.app/Contents/bin/text", b"srv> ")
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
                wait(b"Installed Sketch (org.example.sketch) 2.0.0", b"srvpkg: No valid signature")
                wait(b"Trusted Smoke Publisher", b"Signature, payload and application verified.", b"srv> ")
                serial.sendall(f"run /fat/bin/deskd --profile={PROFILE} --apps-trace\n".encode())
                # The root field identifies a validated system bundle; the
                # launch record separately confirms its desktop application ID.
                wait(f"deskd: profile id={PROFILE_ID} home={PROFILE}".encode(),
                     b"root=/fat/apps/Text.app",
                     b"desktop-launch: app=2", b"desktools: starting role=text", b"deskd: commit")
                def check_bundled_app(title, application, name):
                    start = len(output)
                    search(title + " new app")
                    launch = f"desktop-launch: app={application} pid=".encode()
                    wait(f"root=/fat/apps/{name}.app".encode(),
                         launch, b"async=yes")
                    launch_records = re.sub(APP_STARTUP_TRACE, b"", output[start:])
                    pid = re.search(re.escape(launch) + rb"([0-9]+) ", launch_records)[1]
                    wait(b"deskd: opened pid=" + pid)
                    shortcut("meta_l-w")
                    wait(b"deskd: retired pid=" + pid)

                for app in (
                    ("Calculator", 3, "Calculator"),
                    ("System", 4, "System"),
                    ("Settings", 5, "Settings"),
                    ("Help", 8, "Help"),
                    ("Clock", 9, "Clock"),
                    ("Network Utility", 11, "Network"),
                    ("Find Files", 12, "Find"),
                    ("Profiles", 13, "Profiles"),
                ):
                    check_bundled_app(*app)

                search("Text new app")
                wait(b"root=/fat/apps/Text.app",
                     b"desktop-launch: app=2", b"desktools: starting role=text", b"deskd: commit")
                shortcut("ctrl-q")
                wait(b"desktools: exited role=text failure=0")

                search("Sketch new app")
                wait(b"root=/fat/apps/Sketch.app",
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
                wait(b"root=/fat/apps/Files.app",
                     b"desktools: starting role=files", b"file-result role=files op=3 status=0")
                shortcut("ctrl-l")
                type_text("/usr/apps")
                qmp.key("ret")
                wait(b"file-result role=files op=3 status=0")
                shot("files")
                type_text("Sketch")
                qmp.key("ret")
                wait(b"root=/usr/apps/Sketch.app",
                     b"desksketch: loaded bundle welcome resource", b"deskd: commit")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0")
                type_text("Text")
                qmp.key("ret")
                wait(b"root=/usr/apps/Text.app",
                     b"desktop-launch: app=2", b"desktools: starting role=text", b"deskd: commit")
                shot("text-bundle")
                shortcut("ctrl-q")
                wait(b"desktools: exited role=text failure=0")

                search("Terminal new app")
                wait(b"root=/fat/apps/Terminal.app",
                     b"deskterm: starting", b"deskd: commit")
                type_text("cd /fat/home")
                qmp.key("ret")
                type_text("srvapp open ./Relocated.app")
                qmp.key("ret")
                wait(b"id=srvros.sketch root=/fat/home/Relocated.app",
                     b"desksketch: loaded bundle welcome resource", b"deskd: opened pid=")
                shot("relocated")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0", b"deskd: retired pid=")
                type_text("srvapp open ./TextCopy.app")
                qmp.key("ret")
                wait(b"id=srvros.text root=/fat/home/TextCopy.app",
                     b"desktop-launch: app=0", b"desktools: starting role=text", b"deskd: commit")
                shortcut("ctrl-q")
                wait(b"desktools: exited role=text failure=0")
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
                wait(f"id=org.example.sketch root={PROFILE}/".encode(),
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
                        wait(b"id=org.example.sketch root=",
                             app + b": loaded path=" + DOCUMENT, b"deskd: commit")
                    else:
                        wait(b"root=/fat/apps/Preview.app",
                             app + b": loaded path=" + DOCUMENT, b"deskd: commit")
                    shortcut("ctrl-w")
                    wait(app + b": exited failure=0")

                choose_document(b"srvros.preview")
                shot("open-with")
                launches = output.count(f"id=org.example.sketch root={PROFILE}/".encode())
                shortcut("esc")
                wait(b"deskd: launcher closed")
                if output.count(f"id=org.example.sketch root={PROFILE}/".encode()) != launches:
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

                shortcut("ctrl-l")
                type_text("/fat/package-test")
                qmp.key("ret")
                wait(b"file-result role=files op=3 status=0")
                # Files is tiled left at 1280 by 800. The package is the
                # first item in its table, below the path and column headers.
                qmp.mouse(130 - 940, 242 - 750)
                for button in (1, 0, 1, 0):
                    qmp.call("human-monitor-command", {"command-line": f"mouse_button {button}"})
                    time.sleep(.09)
                wait(b"root=/fat/apps/Packages.app",
                     b"srvpkg: review ready", b"deskd: commit")
                shot("package-review")
                shortcut("esc")
                wait(b"deskd: retired pid=")
                qmp.key("ret")
                wait(b"srvpkg: review ready", b"deskd: commit")
                qmp.key("tab")
                qmp.key("ret")
                wait(b"srvpkg: activation complete", timeout=75)
                shot("package-installed")
                shortcut("esc")
                wait(b"deskd: retired pid=")
                search("Packaged Sketch")
                wait(b"id=org.example.packaged-sketch root=",
                     b"desksketch: loaded bundle welcome resource", b"deskd: commit")
                shortcut("ctrl-w")
                wait(b"desksketch: exited failure=0")

                # Close the resident editor so opening a document must start
                # the bundle with an initial argument, rather than route IPC.
                search("Text window")
                wait(b"deskd: launcher window=")
                shortcut("ctrl-q")
                wait(b"desktools: exited role=text failure=0")
                search("Files window")
                wait(b"deskd: launcher window=")
                shortcut("ctrl-l")
                type_text("/fat/bundle-test")
                qmp.key("ret")
                wait(b"files-location path=/fat/bundle-test")
                type_text("PlainNote")
                qmp.key("ret")
                wait(b"root=/fat/apps/Text.app",
                     b"file-result role=text op=1 status=0 bytes=" + str(len(TEXT_SAMPLE)).encode())
                shortcut("ctrl-end")
                type_text(" saved")
                shortcut("ctrl-s")
                wait(b"file-result role=text op=2 status=0")
                shortcut("ctrl-q")
                wait(b"desktools: exited role=text failure=0")

                shortcut("f10")
                shortcut("end")
                shortcut("ret")
                wait(b"deskd: exited", timeout=60)
                wait(b"srv> ")
                serial.sendall(b"run /fat/bin/sh /fat/package-test/upgrade.sh\n")
                wait(b"Packaged Sketch (org.example.packaged-sketch) 1.0.0")
                wait(b"Packaged Sketch (org.example.packaged-sketch) 2.0.0", timeout=75)
                wait(b"srvpkg: Package conflicts")
                wait(b" status 137", b"package-stage-interrupted", timeout=90)
                wait(b"Packaged Sketch (org.example.packaged-sketch) 2.0.0")
                wait(b"org.example.sketch-package\t2.0.0-1")
                wait(b"Activated org.example.sketch-package 1.0.0-1")
                wait(b"Packaged Sketch (org.example.packaged-sketch) 1.0.0")
                wait(b"Activated org.example.sketch-package 2.0.0-1")
                wait(b"Removed 1 generation(s) and 0 pending marker(s). Kept 0 in use.")
                wait(b"Removed 2 generation(s) and 0 pending marker(s). Kept 0 in use.")
                wait(b"package-removal-verified")
                wait(b"Removed 0 generation(s) and 0 pending marker(s). Kept 1 in use.", timeout=75)
                wait(b" status 137", b"package-live-cleanup-verified", b"srv> ", timeout=75)
                serial.sendall(b"cat /fat/home/bundle.log\n")
                wait(b"bundle-args", b"srv> ")
                serial.sendall(b"cat /fat/home/legacy.log\n")
                wait(b"legacy-path", b"srv> ")
                serial.sendall(b"cat /fat/bundle-test/PlainNote\n")
                wait(TEXT_SAMPLE + b" saved", b"srv> ")
                serial.sendall(b"run /bin/desksketch\n")
                wait(b"/bin/desksketch entry=", b"srv> ")
                if b"failure=1" in output or b"exception:" in output:
                    raise RuntimeError("Guest failure; see serial.log")
                serial.close()
                qmp.stream.close()
                qmp.sock.close()
            finally:
                stop_process(process)
    print(f"desktop-app-bundle: PASS all built-in bundle launches, Sketch and Text relocation, Text document editing, profile upgrades, Open With, document defaults, and signed package installation, inventory, rollback, interruption, removal and cleanup. Evidence: {evidence}")


if __name__ == "__main__":
    main()
