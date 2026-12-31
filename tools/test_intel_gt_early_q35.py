"""Boot the isolated early kernel on a disposable, non-Air OVMF machine."""
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import struct
import sys
import tempfile
import time

import air_efi_trace as trace
from exfat_test_image import ExfatFixture, check_clean_image
import hardware_boot as boot
from hardware_boot_smoke import make_disk, wait_for
from desktop_foundation_smoke import QMP

BUILD = boot.ROOT / "build"
RELEASE = "0123456789abcdef"
RECIPE = ("srvros.storage=ram srvros.workspace-volume=37d8c5d0 "
          f"srvros.desktop-release={RELEASE} srvros.capture=intel-display "
          "srvros.intel-backing=read-only srvros.intel-cache=read-only "
          "srvros.intel-window=read-only srvros.intel-handoff=qualify "
          "srvros.intel-gt-preflight=read-only srvros.intel-firmware=read-only "
          "srvros.intel-wake=trial srvros.capture-failure=reboot "
          "srvros.intel-engines=read-only srvros.intel-completion=read-only "
          "srvros.intel-ring=gt-bootstrap-early-v1")


KERNEL = "intel-gt-early"
if sys.argv[1:] == ["--scanout"]:
    KERNEL = "intel-gt-scanout"
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-scanout-v3")


PRESENT = "intel-present: stop=efi-seed"
OBSERVER = "intel-handoff-check: stop=efi-seed"
HALT = "intel-early: halted before console or device drivers"
if sys.argv[1:] == ["--handoff"] or sys.argv[1:2] == ["--host-handoff"]:
    KERNEL = "intel-gt-handoff"
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-handoff-v1").replace(
        "srvros.intel-wake=trial", "srvros.intel-wake=disabled")


if sys.argv[1:] == ["--ring-check"]:
    KERNEL = "intel-gt-ring-check"
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-ring-check-v1")


if sys.argv[1:] == ["--entry-check"]:
    KERNEL = "intel-gt-entry-check"
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-entry-check-v1")


if sys.argv[1:] == ["--wake-check"]:
    KERNEL = "intel-gt-wake-check"
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-wake-check-v1")


def workspace(root, recipe):
    volume = root / "volume.exfat"
    uuid = recipe.split("srvros.workspace-volume=")[1].split()[0]
    with volume.open("wb") as stream:
        stream.truncate(128*1024*1024)
    subprocess.run(["/usr/sbin/mkfs.exfat", "-c", "128K", volume], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["/usr/sbin/tune.exfat", "-I", "0x"+uuid, volume], check=True, stdout=subprocess.DEVNULL)
    fixture = ExfatFixture(volume.read_bytes())
    fixture.add_directory_files("srvros-work", {".workspace": f"SRVROS-WORKSPACE-V1 {uuid}\n".encode()})
    mbr = bytearray(512)
    mbr[450] = 7
    struct.pack_into("<II", mbr, 454, 2048, len(fixture.data)//512)
    mbr[510:] = b"\x55\xaa"
    with (root / "stick.img").open("wb") as stream:
        stream.write(mbr)
        stream.seek(2048*512)
        stream.write(fixture.data)


def verify_saved(root, expected, desktop, battery=False, survey=None):
    volume = root / "volume.exfat"
    with (root / "stick.img").open("rb") as stream:
        stream.seek(2048*512)
        volume.write_bytes(stream.read())
    check_clean_image(volume)
    fixture = ExfatFixture(volume.read_bytes())
    base = "srvros-work/Logs"
    sessions = [n for n, _ in fixture.entries(fixture.read(base)) if n.startswith("session-")]
    if expected in (AUTO, BCM, AIR72_PREFLIGHT):
        assert len(sessions) == 1, sessions
        start = fixture.read(f"{base}/{sessions[0]}/boot.log")
        final = fixture.read(f"{base}/{sessions[0]}/exit.log")
        assert RELEASE.encode() in start and RELEASE.encode() in final
        assert expected.encode() in final and b"deskd: exited" not in final
        if expected == AIR72_PREFLIGHT:
            assert b"Checking sleep resources" in start
            assert b"air72-s3:" not in start and final.count(b"air72-s3:") == 1
            assert b"air72-events" not in final and b"air72-arm:" not in final
            assert b"air72-connect:" not in final
            assert b"s3-vector:" not in final and b"air72-ecss:" not in final
            assert b"air72-igdm:" not in final and b"air72-gpio:" not in final
            assert b"air72-fields:" not in final and b"s3-irq:" not in final and b"s3-interrupts:" not in final
            assert b"air72-peer" not in start + final
            assert b"air72-interval:" not in start + final
            for prefix in (b"air72-step:", b"air72-trace:", b"air72-policy:", b"air72-methods:", b"air72-mirrors:", b"air72-controller:", b"s3-dispatch:", b"air72-resources:", b"air72-entry:", b"PHYSICAL S3"):
                assert prefix not in start + final
            assert b"air72-pci:" not in start + final and b"air72-sources:" not in start + final
            assert b"air72-route:" not in final and b"air72-lid:" not in final and b"CLOSE THE LID NOW" not in final
            assert b"xhci: resume-links" not in start + final
            assert b"xhci: isolated-reader" not in start + final
            assert b"xhci-reset:" not in start
            if survey in ("s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                assert final.count(b"xhci-reset:") == 1 and b"SrvrColdTrial001" not in start + final
                assert final.index(expected.encode()) < final.index(
                    b"xhci-reset: halted=1 cleared=1 fresh=1 devices=1 port=1 speed=4 "
                    b"serial=1 descriptors=1 geometry=1 sector=1") < final.index(b"xhci-state: restored=0")
            else:
                assert b"xhci-reset:" not in final
            if survey in ("s3-state", "s3-connect", "s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                assert final.count(b"xhci-state:") == 2 and b"xhci-reader:" not in final
                assert final.index(b"air72-s3-usb: revoked=1") < final.index(
                    b"xhci-state: ports=1 stopped=3 saved=1") < final.index(b"xhci-sleep: idle=1")
                assert final.index(expected.encode()) < final.index(
                    b"xhci-state: restored=0 command_ring=1 resumed=1") < final.index(b"xhci-sleep: held=1")
            else:
                assert b"xhci-state:" not in final
            if survey in ("s3-xhci", "s3-state", "s3-connect", "s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                for snapshot in (start, final):
                    assert snapshot.count(b"xhci: workspace-port=") == 1
                    port = snapshot.index(b"xhci: workspace-port=")
                    assert snapshot[port:].splitlines()[0].endswith(b" ready=1")
                    assert snapshot.count(b"xhci-media:") == 1
                    assert port < snapshot.index(b"usb-storage: usb0") < snapshot.index(
                        b"xhci-media: port=1 speed=4 packet=1024/1024") < snapshot.index(
                        b"workspace: ready at /work/srvros-work")
                assert final.count(b"xhci-sleep:") == 2
                assert final.index(b"air72-s3-usb: revoked=1") < final.index(
                    b"xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1") < final.index(expected.encode()) < final.index(
                    b"xhci-sleep: held=1 master_restored=1 running=1 noop=1 u0=1 sector_match=1") < final.rindex(
                    b"workspace: ready at /work/srvros-work") < final.index(b"air72-s3-usb: held=1")
            else:
                assert b"xhci-sleep:" not in final
            if survey in ("s3-arm", "s3-xhci", "s3-state", "s3-connect", "s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                assert final.count(b"air72-s3-usb:") == 2
                assert final.index(b"workspace: unmounted; USB writes disabled") < final.index(
                    b"air72-s3-usb: revoked=1 generation=1") < final.index(expected.encode()) < final.index(
                    b"air72-s3-usb: held=1 reopened=1 generation=1")
            else:
                assert b"air72-s3-usb:" not in final
            assert b"s3-rehearsal:" not in final and b"s3-private:" not in final
            assert b"air72-s3-memory:" not in final and b"air72-s3-events:" not in final
            assert b"air-bcm4360-result:" not in final and b"Attaching the driver" not in final
            assert b"init: started pid=" not in final
        if expected == BCM:
            assert b"Saving the startup log before checking the card" in start
            if b"Air7,1 Wi-Fi attach only" in start or b"Air7,1 radio preparation" in start or b"Air7,1 Receive-only trial" in start:
                assert b"air71-wifi: ordinary network worker deferred" in start
                assert b"air71-wifi: attach-only 03:00.0" not in final
                assert b"air71-wifi: prepare 03:00.0" not in final
                assert b"air71-wifi: receive 03:00.0" not in final
                assert b"air-bcm4360: session=radio" not in final
            assert b"air-bcm4360-checkpoint:" not in start
            assert b"Opening one receive window" not in final
            assert b"Listening for beacons and servicing" not in final
            assert b"mastered=1" not in final and b"air-bcm4360: rounds=" not in final
            rc6 = b"srvros.bcm4360=rc6" in start
            idle = rc6 or b"srvros.bcm4360=idle" in start
            assert b"air72-pack" not in final and b"smc-battery:" not in final
            assert b"air72-battery:" not in final and b"desktop-battery-source:" not in final
            assert b"air72-backlight:" not in final and b"desktop-panel-trial:" not in final
            assert b"air72-home:" not in final and b"air72-brightness:" not in final
            if rc6:
                assert b"intel-idle-engine:" not in final and b"air72-rc6:" not in final
            if idle:
                assert final.count(b"air72-guard: mode=vm ") == 1
                assert b" rounds=64 " in final and b"early=0 fired=0 passed=1" in final
                assert b"air72-idle: phase=" not in final
            if idle or b"srvros.bcm4360=park" in start:
                from hardware_ap_owner import ap_owner_result
                owner = ap_owner_result(final.decode(errors="replace"))
                assert owner and owner["mode"] == "vm" and owner["cpus"] == 4
                assert final.count(b"air72-park: mode=vm edges=8 config=0 complete=1") == 1
                assert b"air72-park: phase=" not in final
            if idle or b"srvros.bcm4360=park" in start or b"srvros.bcm4360=discharge" in start or b"srvros.bcm4360=power" in start or b"srvros.bcm4360=desktop" in start or b"srvros.bcm4360=check" in start:
                assert b"Automatic Wi-Fi input" not in final and b"Input is hidden." not in final
                assert b"proof_step=" not in final
            if b"srvros.bcm4360=home" in start:
                assert b"Interactive Home." in start and b"Automatic Wi-Fi input" not in final
                assert b"Input is hidden." not in final and b"proof_step=" not in final
            if b"srvros.bcm4360=wifi" in start or b"srvros.bcm4360=reconnect" in start or b"srvros.bcm4360=connected" in start or b"srvros.bcm4360=daily" in start or b"srvros.bcm4360=saved" in start:
                assert b"Starting built-in Wi-Fi" in start and b"Network selection deferred" in start
                assert b"air71-wifi: attach-only" not in final and b"air-bcm4360: controller=" not in final
                assert b"Automatic Wi-Fi input" not in final and b"Input is hidden." not in final
            if b"srvros.bcm4360=gateway" in start:
                assert b"Air7,1 gateway trial" in start and b"WPA2 peer check" not in final
                assert b"Input is hidden." not in final and b"dhcp_registered=" not in final
            if b"srvros.bcm4360=endurance" in start:
                assert b"Air7,1 endurance trial" in start and b"WPA2 peer check" not in final
                assert b"Input is hidden." not in final and b"dhcp_registered=" not in final
            if b"srvros.bcm4360=worker" in start:
                assert b"Air7,1 worker trial" in start and b"WPA2 peer check" not in final
                assert b"Input is hidden." not in final and b"dhcp_registered=" not in final
            if b"srvros.bcm4360=http" in start:
                assert b"Air7,1 HTTP trial" in start and b"WPA2 peer check" not in final
                assert b"Input is hidden." not in final and b"dhcp_registered=" not in final
            if b"srvros.bcm4360=dhcp" in start:
                assert b"encrypted DHCP trial" in start and b"WPA2 peer check" not in final
                assert b"Input is hidden." not in final and b"dhcp_registered=" not in final
            if b"srvros.bcm4360=wpa-proof" in start:
                assert b"Automatic Wi-Fi input" not in final and b"Input is hidden." not in final
                assert b"WPA2 trial" in start and b"WPA2 peer check" not in final and b"proof_step=" not in final
            if b"srvros.bcm4360=associate" in start:
                assert b"Association trial" in start and b"link_stage=" not in final
            if b"srvros.bcm4360=probe-once" in start:
                assert b"Single probe trial" in start and b"probe_sent=" not in final
            if b"srvros.bcm4360=tx-hold" in start:
                assert b"Held TX trial" in start
            if b"srvros.bcm4360=receive" in start or b"srvros.bcm4360=sustain" in start or b"srvros.bcm4360=discover" in start:
                assert b"Receive-only trial" in start
            assert final.count(b"air-bcm4360: timer_escape=1") == 1
            assert final.count(b"air-bcm4360: rx_publish=deferred") == 1
            assert b"air-bcm4360-checkpoint: phase=profile clean=0 retired=1" in final
            assert b"init: started pid=" not in final and b"Attaching the driver" not in final
        return
    if expected == HOME:
        assert len(sessions) == 2, sessions
        for session in sessions:
            final = fixture.read(f"{base}/{session}/exit.log")
            assert RELEASE.encode() in final and b"deskd: exited" in final
            assert (b"desktop-session: returned complete=yes" if battery else b"desktop-home: returned complete=yes") in final
        return
    assert len(sessions) == 1, sessions
    saved = fixture.read(f"{base}/{sessions[0]}/boot.log")
    assert expected.encode() in saved and RELEASE.encode() in saved
    if desktop:
        final = fixture.read(f"{base}/{sessions[0]}/exit.log")
        assert b"intel-desktop: v=1 step=1 sessions=0 frames=0" in final
        assert b"laptop-capture: completed=NO" in final and b"gt-desktop-v" in final
    assert (b"reset=0 flip=0 measured=0" if expected == PRESENT else b"wake=0 reset=0 flip=0") in saved


AIR72_PREFLIGHT = "air72-s3: refused=board sleep=0"
BCM = "air-bcm4360-result: match=1 phase=profile retired=1 ready=0"
AUTO = "air-edimax-auto-result: available=0 parked=1 prepared=0 published=0 visible=0 return_safe=0"
HOME = "desktop-home: display=framebuffer early=efi-seed"


def exercise_home_usb(root, serial, vm, ui, generation):
    """Replace devices beside the live workspace before saving each session."""
    if generation == 1:
        image = root / "spare.img"
        with image.open("wb") as stream:
            stream.truncate(32 * 1024 * 1024)
        subprocess.run(["mkfs.exfat", "-L", "SPARE", str(image)], check=True,
                       stdout=subprocess.DEVNULL)
        ui.call("blockdev-add", {"driver": "raw", "node-name": "spare",
                "file": {"driver": "file", "filename": str(image)}})
    devices = [("usb-kbd", "keys", {}), ("usb-mouse", "pointer", {}),
               ("usb-storage", "removable", {"drive": "spare"})]
    for port, (driver, name, args) in enumerate(devices, 2):
        ui.call("device_add", dict(driver=driver, id=name, port=str(port), bus="xhci.0", **args))
    path = f"/usb{generation}"
    wait_for(serial, lambda s: f"path={path} state=1" in s and
             sum("usb-hotplug: port=" in line and "attached=1" in line for line in s.splitlines()) == 3*generation, vm, 45)
    ui.mouse(10, 5)
    for _, name, _ in reversed(devices):
        ui.call("device_del", {"id": name})
    wait_for(serial, lambda s: f"usb-media: removed {path}" in s and
             s.count("usb-hotplug: removed") == 3*generation, vm, 45)
    print("PASS live Home USB cycle", generation, flush=True)


def keyboard_profile(recipe):
    tokens = recipe.split()
    if "srvros.smc=air71-range" in tokens:
        return "range"
    return "limited" if "srvros.smc=air71-keys" in tokens else None


def exercise_air71_keys(ui, serial, vm, session, keylight):
    # A non-Air VM must receive the keys without issuing panel or codec writes.
    # Each receipt also makes the next key independent of the UI poll interval.
    keys = ("f2", "f1", "f12", "f11", "f10", "f10")
    for key in keys + (("f5", "f6") if keylight else ()):
        marker = (f"air71-light: key={key.upper()} percent=-1" if key in ("f1", "f2")
                  else f"air71-keylight-input: received {key.upper()} result=-1" if key in ("f5", "f6")
                  else f"air71-keys: {key.upper()} pressed")
        before = serial.read_text(errors="replace").count(marker)
        ui.key(key)
        wait_for(serial, lambda text: text.count(marker) == before + 1, vm, 15)
    if keylight == "range":
        for key in ("f6", "f5"):
            marker = f"air71-repeat: {key.upper()} result=-1"
            before = serial.read_text(errors="replace").count(marker)
            event = {"type":"key", "data":{"down":True, "key":{"type":"qcode", "data":key}}}
            ui.call("input-send-event", {"events":[event]})
            try:
                wait_for(serial, lambda text: text.count(marker) >= before + 2, vm, 10)
            finally:
                event["data"]["down"] = False
                ui.call("input-send-event", {"events":[event]})
            time.sleep(.3)
            released = serial.read_text(errors="replace").count(marker)
            time.sleep(.25)
            assert serial.read_text(errors="replace").count(marker) == released
        print("PASS F5/F6 repeat and release on unsupported controller", session, flush=True)
    print("PASS Air7,1 brightness and audio key delivery, session", session, flush=True)


def exercise_home(root, serial, vm, usb_hotplug=False, battery=False, model=False, services=False, keylight=None):
    ui = QMP(root/"qmp")
    try:
        for count in (1, 2):
            wait_for(serial, lambda s: s.count("deskd: ready;") == count, vm, 100)
            if model:
                # Exit between reports. A fixed delay can send the exit chord
                # in the middle of a periodic serial line on a busy host.
                prefix = f"battery-monitor-events: epoch={count} "
                wait_for(serial, lambda s: sum(line.startswith(prefix) and line.endswith(" final=0")
                                               for line in s.splitlines()) >= 2, vm, 45)
            time.sleep(1)
            if services:
                exercise_air71_keys(ui, serial, vm, count, keylight)
            if usb_hotplug:
                exercise_home_usb(root, serial, vm, ui, count)
            ui.mouse(60, 45)
            ui.call("human-monitor-command", {"command-line": "sendkey ctrl-alt-esc"})
            wait_for(serial, lambda s: s.count("workspace-log: final=saved") == count, vm, 45)
            time.sleep(.5)
            for key in ("desktop home" if count == 1 else "reboot"):
                ui.key("spc" if key == " " else key)
            # Reboot can close QMP before a separate key-up arrives.
            ui.call("human-monitor-command", {"command-line": "sendkey ret"})
        vm.wait(timeout=30)
    except Exception:
        print(serial.read_text(errors="replace")[-1800:])
        raise
    finally:
        ui.stream.close()
        ui.sock.close()
    log = serial.read_text(errors="replace")
    assert "init: readiness=ready" in log and "init: deferred=" not in log
    assert log.count(HOME) == 2 and "workspace: unmounted; USB writes disabled" in log
    if keylight == "range":
        summaries = re.findall(r"air71-keylight: F5=(\d+) F6=(\d+) checked=0 match=0", log)
        assert len(summaries) == 2 and all(int(n) >= 4 for pair in summaries for n in pair)
    elif keylight:
        assert log.count("air71-keylight: F5=1 F6=1 checked=0 match=0") == 2
    if services:
        assert log.count("desktop-session: providers brightness=1 audio=1 thermal=1 smc=1 ethernet=1;") == 1
        assert log.count("air71-keys: dim=1 raise=1 lowered=0 raised=0") == 2
        assert log.count("air71-keys: F10 pressed") == 4
        assert log.count("air71-keys: F11 pressed") == log.count("air71-keys: F12 pressed") == 2
        assert "air71-audio:" not in log
        assert log.count("air71-brightness: changes=0 initial=0 selected=0 returned=0 errors=0") == 2
    if model:
        from battery_home_monitor_smoke import check_rollups
        check_rollups(serial.read_bytes(), 2)
        assert log.count("battery-home-return: idle=1 held=1") == 2
    elif battery:
        assert log.count("battery-native: REFUSED check=pci-gpu") == 2
        assert "battery: phase=sample" not in log and "battery-service: retired" not in log
    assert log.count("desktop-session: returned complete=yes" if battery else "desktop-home: returned complete=yes") == log.count("deskd: exited") == 2
    assert log.count("intel-desktop: v=1 step=1 sessions=0 frames=0 retired=0 tiles=0 stores=0 invalidations=0") == 2
    assert "laptop-capture:" not in log and "deskd: gfx-present begin" not in log
    assert "intel-bootstrap-reset:" not in log and "intel-gfx: intel-" not in log


def run_battery_model(root, recipe):
    # Pass the model DSDT as data so OVMF retains its own DSDT.
    from displayd_resolution_smoke import build_iso
    services = "srvros.laptop-services=brightness" in recipe.split()
    kernel = BUILD / ("air71-services" if services else "air71-desktop") / "vm.elf"
    iso = build_iso(str(boot.ROOT), str(root), 1280, 800, os.environ.copy(),
                    kernel, BUILD / "initramfs.tar", recipe)
    workspace(root, recipe)
    serial = root / "serial"
    extra = []
    fixture = boot.ROOT / "tools/fixtures/acpi/battery-runtime.asl"
    (root / "battery.asl").write_text("#define BATTERY_AIR61 1\n#define BATTERY_FAULT 83\n" + fixture.read_text())
    subprocess.run(["iasl", "-p", root / "battery", root / "battery.asl"], check=True)
    extra.extend(["-acpitable", f"sig=BTST,data={root}/battery.aml"])
    cmd = [os.getenv("QEMU", "qemu-system-x86_64"), "-M", "q35",
           "-drive", f"if=pflash,format=raw,readonly=on,file={os.environ['OVMF_CODE']}",
           "-m", "2G", "-cdrom", iso, "-boot", "d", "-nic", "none",
           "-device", "qemu-xhci,id=xhci", "-drive",
           f"if=none,id=stick,format=raw,file={root / 'stick.img'}",
           "-device", "usb-storage,drive=stick,bus=xhci.0",
           "-qmp", f"unix:{root / 'qmp'},server=on,wait=off",
           "-serial", f"file:{serial}", "-display", "none", "-monitor", "none", "-no-reboot", *extra]
    # QMP key-down on the default PS/2 keyboard does not produce typematic
    # make codes. Exercise the same USB HID repeat clock as the laptop.
    if keyboard_profile(recipe) == "range":
        cmd.extend(["-device", "usb-kbd,bus=xhci.0"])
    with subprocess.Popen(cmd) as vm:
        try:
            exercise_home(root, serial, vm, battery=True, model=True, services=services,
                          keylight=keyboard_profile(recipe))
        finally:
            if vm.poll() is None:
                vm.terminate()
            if serial.exists():
                (BUILD / "review").mkdir(exist_ok=True)
                shutil.copy(serial, BUILD / "review/air71-model.log")
    verify_saved(root, HOME, False, True)
    print("PASS two monitored Home sessions and saved exits")


def run(root, recipe, expected, helper=True, stage=None, usb_hotplug=False):
    battery = "srvros.battery=on" in recipe.split()
    home = expected == HOME
    bcm = home and bool({"srvros.bcm4360=attach", "srvros.bcm4360=prepare", "srvros.bcm4360=receive", "srvros.bcm4360=sustain", "srvros.bcm4360=discover", "srvros.bcm4360=tx-hold", "srvros.bcm4360=probe-once", "srvros.bcm4360=associate", "srvros.bcm4360=wpa-proof", "srvros.bcm4360=dhcp", "srvros.bcm4360=http", "srvros.bcm4360=wifi", "srvros.bcm4360=saved", "srvros.bcm4360=savedcheck", "srvros.bcm4360=daily", "srvros.bcm4360=connected", "srvros.bcm4360=reconnect", "srvros.bcm4360=gateway", "srvros.bcm4360=endurance", "srvros.bcm4360=worker", "srvros.bcm4360=home", "srvros.bcm4360=rc6", "srvros.bcm4360=idle", "srvros.bcm4360=park", "srvros.bcm4360=discharge", "srvros.bcm4360=power", "srvros.bcm4360=desktop", "srvros.bcm4360=check"}.intersection(recipe.split()))
    auto = bcm or home and bool({"srvros.usb-network=edimax5-auto", "srvros.usb-network=edimax5-replug", "srvros.usb-network=edimax5-surprise"}.intersection(recipe.split()))
    survey = bcm and stage and boot.air72_preflight_mode(stage / "initramfs.tar")
    if auto:
        expected = AIR72_PREFLIGHT if survey else BCM if bcm else AUTO
    present = home or expected == PRESENT
    observe = present or expected == OBSERVER
    progress = trace.seed(RELEASE) if observe else {}
    extra = []
    if observe:
        symbols = subprocess.check_output(["nm", (stage or BUILD / KERNEL) / "srvros.elf"], text=True)
        if home:
            mp = any("srvros.bcm4360="+name in recipe.split() for name in ("park","idle","rc6"))
            profile = boot.verify(stage, RELEASE)["config_version"] if stage else ""
            if profile.startswith((boot.AIR71_WIFI, boot.AIR71_RECONNECT, boot.AIR71_CONNECTED, boot.AIR71_DAILY, boot.AIR71_SAVED, boot.AIR71_SAVEDCHECK)):
                check = profile.startswith(boot.AIR71_SAVEDCHECK)
                saved = check or profile.startswith(boot.AIR71_SAVED)
                daily = profile.startswith(boot.AIR71_DAILY)
                connected = profile.startswith(boot.AIR71_CONNECTED)
                assert battery == (connected or daily or saved)
                if connected or daily or saved:
                    assert " T battery_home_display_session_run" in symbols
                    kernel = (stage / "srvros.elf").read_bytes()
                    assert (b"--wifi-connected" in kernel) == connected
                    assert (b"--wifi-daily" in kernel) == (daily or (saved and not check))
                    assert (b"--wifi-saved-check" in kernel) == check
                reconnect = profile.startswith(boot.AIR71_RECONNECT)
                mode = ("savedcheck" if check else "saved" if saved else "daily" if daily else
                        "connected" if connected else "reconnect" if reconnect else "wifi")
                assert bcm and recipe.split().count("srvros.bcm4360=" + mode) == 1
                assert (b"--wifi-reconnect" in (stage / "srvros.elf").read_bytes()) == reconnect
                for name in ("air_bcm4360_home_start", "air_bcm4360_personal", "air_bcm4360_retired",
                             "wifi_service_join", "wifi_service_rearm_connection", "display_profile_is_air71_board",
                             "audio_init_air71", "smc_air71_keys_init", "audio_home_finish"):
                    assert " T " + name + "\n" in symbols, name
                assert ("bcm_home_wrap" in symbols) == saved and "bcm_trial_wrap" not in symbols
            if profile.startswith((boot.AIR71_ATTACH, boot.AIR71_PREPARE, boot.AIR71_RECEIVE, boot.AIR71_SUSTAIN, boot.AIR71_DISCOVER, boot.AIR71_HOLD, boot.AIR71_PROBE, boot.AIR71_ASSOC, boot.AIR71_WPA, boot.AIR71_DHCP, boot.AIR71_HTTP, boot.AIR71_WORKER, boot.AIR71_ENDURANCE, boot.AIR71_GATEWAY)):
                prepare = profile.startswith((boot.AIR71_PREPARE, boot.AIR71_RECEIVE, boot.AIR71_SUSTAIN, boot.AIR71_DISCOVER, boot.AIR71_HOLD, boot.AIR71_PROBE, boot.AIR71_ASSOC, boot.AIR71_WPA, boot.AIR71_DHCP, boot.AIR71_HTTP, boot.AIR71_WORKER, boot.AIR71_ENDURANCE, boot.AIR71_GATEWAY))
                mode = "receive" if profile.startswith(boot.AIR71_RECEIVE) else "prepare" if prepare else "attach"
                if profile.startswith(boot.AIR71_SUSTAIN):
                    mode = "sustain"
                if profile.startswith((boot.AIR71_WORKER, boot.AIR71_ENDURANCE, boot.AIR71_GATEWAY)):
                    mode = "worker" if profile.startswith(boot.AIR71_WORKER) else "gateway" if profile.startswith(boot.AIR71_GATEWAY) else "endurance"
                    assert (" T net_gateway_lease_current\n" in symbols) == (mode == "gateway")
                    for name in ("net_bounded_connection_start_worker", "net_http_series_worker",
                                 "net_bounded_connection_stop_worker"):
                        assert " T " + name + "\n" in symbols, name
                if profile.startswith(boot.AIR71_HTTP):
                    mode = "http"
                    for name in ("net_dhcp_request_bounded", "net_dns_resolve_bounded", "net_http_status_bounded"):
                        assert " T " + name + "\n" in symbols, name
                if profile.startswith(boot.AIR71_DHCP):
                    mode = "dhcp"
                    assert " T net_dhcp_request_bounded\n" in symbols
                if profile.startswith(boot.AIR71_WPA):
                    mode = "wpa-proof"
                if profile.startswith(boot.AIR71_ASSOC):
                    mode = "associate"
                if profile.startswith(boot.AIR71_PROBE):
                    mode = "probe-once"
                if profile.startswith(boot.AIR71_HOLD):
                    mode = "tx-hold"
                if profile.startswith(boot.AIR71_DISCOVER):
                    mode = "discover"
                    for name in ("wifi_service_publish_observations", "wifi_service_observation_page", "wifi_service_remove"):
                        assert " T " + name + "\n" in symbols, name
                assert bcm and recipe.split().count("srvros.bcm4360=" + mode) == 1
                for name in ("air_bcm4360_prepare", "sta_prepare"):
                    assert (" T " + name + "\n" in symbols) == prepare, name
                for name in ("air_bcm4360_probe", "sta_attach", "display_profile_is_air71_board",
                             "air_bcm4360_retired", "air_bcm4360_result"):
                    assert " T " + name + "\n" in symbols, name
                assert (" T air_bcm4360_prove\n" in symbols) == (mode in ("wpa-proof", "dhcp", "http", "worker", "endurance", "gateway"))
                for name in ("bcm_trial_wrap", "bcm_home_wrap", "air_bcm4360_home_start"):
                    assert " " + name + "\n" not in symbols, name
            if bcm and not mp and b"air72-battery: started=" in ((stage or BUILD / KERNEL) / "srvros.elf").read_bytes():
                assert " T smc_air72_battery_init" in symbols
                if " T smc_air72_home_init" in symbols:
                    for name in ("display_present_brightness", "gui_light_air72", "audio_init_air72",
                                 "audio_home_finish", "xhci_hotplug_start", "xhci_hotplug_finish",
                                 "usb_media_finish"):
                        assert " T " + name + "\n" in symbols, name
                assert " W battery_service_status" in symbols and " T smc_battery_status" in symbols
                assert " W battery_control_request" in symbols and " T battery_home_desktop_session_run" not in symbols
            else:
                assert " T battery_home_desktop_session_run" in symbols
            assert " T desktop_home_session_run" in symbols
        else:
            assert "intel_observation_report" in symbols
        ring = "gt-bootstrap-ring-check-v1" in recipe
        entry = ring or "gt-bootstrap-entry-check-v1" in recipe
        d3idle = "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1" in recipe.split()
        assert ("air71_d3_idle_wait" in symbols) == d3idle
        d3 = d3idle or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1" in recipe.split()
        assert ("air71_d3_cycle" in symbols) == d3
        preack = d3 or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1" in recipe.split()
        assert ("air71_pre_ack" in symbols) == preack
        crst = preack or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1" in recipe.split()
        assert ("air71_link_reset" in symbols) == crst
        if crst and "air71_audio_begin" in symbols:
            assert "air71_audio_step" in symbols and "air71_audio_halt" in symbols
        restart = crst or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1" in recipe.split()
        assert ("air71_controller_cycle" in symbols) == restart
        routes = restart or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1" in recipe.split()
        assert ("air71_route_query" in symbols) == routes
        codec = routes or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1" in recipe.split()
        assert ("air71_codec_query" in symbols) == codec
        wpulse = "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1" in recipe.split()
        assert ("air71_well_pulse" in symbols) == wpulse
        hreset = wpulse or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1" in recipe.split()
        assert ("air71_hdmi_reset" in symbols) == hreset
        hwake = hreset or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1" in recipe.split()
        assert ("air71_hdmi_wake" in symbols) == hwake
        widget = hwake or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1" in recipe.split()
        assert ("air71_hdmi_widgets" in symbols) == widget
        vendor = widget or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1" in recipe.split()
        assert ("air71_display_vendor" in symbols) == vendor
        transfer = vendor or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1" in recipe.split()
        assert ("air71_well_transfer" in symbols) == transfer
        bcs_idle = codec or transfer or "srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1" in recipe.split()
        wake = entry or bcs_idle or "gt-bootstrap-wake-check-v1" in recipe or "gt-bootstrap-wake-check-vcs1-v1" in recipe or "gt-bootstrap-wake-check-vcs1-pch-v1" in recipe or "gt-bootstrap-wake-check-vcs1-c7s-v1" in recipe or "gt-bootstrap-wake-check-vcs1-depth-v1" in recipe or "gt-bootstrap-wake-check-vcs1-rtc-v1" in recipe or "gt-bootstrap-wake-check-rc6-idle-v1" in recipe or "gt-bootstrap-wake-check-vcs1-c3-v1" in recipe
        assert ("intel_ring_entry_run" in symbols) == (present or entry or bcs_idle)
        assert ("air_bcs_store_allowed" in symbols) == bcs_idle
        if bcs_idle:
            assert all(name in symbols for name in ("intel_blitter_disable", "intel_completion_observe", "ring_write"))
        assert ("intel_gt_wake_probe_report" in symbols) == (present or wake)
        assert ("intel_air_desktop_open" in symbols) == (home or "gt-desktop-v" in recipe)
        assert "intel_ring_transition_run" not in symbols
        for name in ("intel_bdw_gt_bootstrap_run", "intel_bdw_primary_flip_begin"):
            assert (name in symbols) == present
        if not present:
            assert "intel_native_scanout" not in symbols
        if helper or home:
            workspace(root, recipe)
            extra = ["-device", "qemu-xhci,id=xhci", "-drive",
                     f"if=none,id=stick,format=raw,file={root / 'stick.img'}",
                     "-device", "usb-storage,drive=stick,bus=xhci.0"]
            if survey in ("s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                extra[-1] += ",serial=SrvrColdTrial001"
    if home:
        rc6 = "srvros.bcm4360=rc6" in recipe.split()
        if "srvros.bcm4360=discharge" in recipe.split():
            assert " T smc_air72_battery_init" in symbols and " t air72_idle_install" in symbols
        assert ("intel_air72_rc6_edge" in symbols) == rc6
        idle = rc6 or "srvros.bcm4360=idle" in recipe.split()
        park = idle or "srvros.bcm4360=park" in recipe.split()
        assert ("air72_idle_edge" in symbols) == idle
        assert ("ap_probe_request" in symbols) == park
        if park:
            extra.extend(["-smp", "4"])
        if keyboard_profile(recipe) == "range":
            extra.extend(["-device", "usb-kbd,bus=xhci.0"])
        extra.extend(["-qmp", f"unix:{root / 'qmp'},server=on,wait=off"])
    if stage is None:
        (root / "loader").mkdir()
        for path, src in (("srvros.elf", f"{KERNEL}/srvros.elf"),
                          ("initramfs.tar", "intel-gt-scanout/initramfs.tar" if KERNEL != "intel-gt-early" else "initramfs.tar"),
                          (boot.AIR_HANDOFF, "intel-gt-early/AIRBOOT.EFI"),
                          ("loader/BOOTX64.EFI", "limine-binary/BOOTX64.EFI")):
            (root / path).symlink_to(BUILD / src)
        prefix = f"boot():/EFI/srvros/{RELEASE}"
        (root / "loader/limine.conf").write_text(
            f"timeout: 0\nserial: yes\n\n/Early test\n    protocol: limine\n"
            f"    path: {prefix}/srvros.elf\n    cmdline: {recipe}\n"
            f"    module_path: {prefix}/initramfs.tar\n    module_string: initramfs\n")
        shutil.copy(root / "loader/limine.conf", root / "limine.conf")
        files = ["srvros.elf", "initramfs.tar", "limine.conf", boot.AIR_HANDOFF,
                 "loader/BOOTX64.EFI", "loader/limine.conf"]
        (root / "manifest.json").write_text(json.dumps({"sha256": {f: boot.digest(root / f) for f in files}}))
    grub = root / "grub.cfg"
    grub.write_text("serial --unit=0 --speed=115200\nterminal_output console serial\n" +
                    boot.grub_config("5352-5652", RELEASE, handoff_releases=(RELEASE,) if helper or observe else (),
                                     trace_releases=(RELEASE,) if observe else ()).replace(
                        "set timeout=5", "set timeout=0"))
    loader = root / "BOOTX64.EFI"
    subprocess.run(["grub-mkstandalone", "-O", "x86_64-efi", "--locales=", "--fonts=",
                    "--modules=part_gpt fat chain search search_fs_uuid normal serial terminal loadenv",
                    "-o", loader, f"boot/grub/grub.cfg={grub}"], check=True)
    disk, serial = root / "esp.img", root / "serial"
    make_disk(disk, loader, stage or root, RELEASE, progress=progress,
              efi_fault="missing-helper" if observe and not helper else None)
    with subprocess.Popen([os.getenv("QEMU", "qemu-system-x86_64"), "-M", "q35,accel=tcg",
                           "-m", "2G", "-drive", f"if=pflash,format=raw,readonly=on,file={os.environ['OVMF_CODE']}",
                           "-drive", f"format=raw,file={disk}", "-serial", f"file:{serial}",
                           "-display", "none", "-monitor", "none", "-no-reboot", "-nic", "none", *extra]) as vm:
        try:
            terminal = "intel-early:"
            if observe:
                terminal = "laptop-capture: returning to Ubuntu" if helper else "laptop-capture: HALTED"
            if auto:
                terminal = "air-bcm4360: saved=1 unmounted=1" if bcm else "air-edimax-auto: saved=1 unmounted=1"
                if survey:
                    terminal = "air72-s3: saved=1 unmounted=1"
                if survey in ("s3-reset", "s3-lid", "s3-route", "s3-wake", "s3-peers", "s3-controller", "s3-return", "s3-entry"):
                    deadline = time.monotonic() + 90
                    while vm.poll() is None and time.monotonic() < deadline:
                        if serial.exists():
                            tail = serial.read_text(errors="replace")[-1200:]
                            assert "USB test incomplete." not in tail and "Workspace unavailable." not in tail, tail
                        time.sleep(.2)
                    assert vm.poll() == 0
                else:
                    assert vm.wait(timeout=90) == 0
            elif home:
                exercise_home(root, serial, vm, usb_hotplug, battery, keylight=keyboard_profile(recipe),
                              services=battery and "srvros.laptop-services=brightness" in recipe.split())
                if usb_hotplug:
                    check_clean_image(root / "spare.img")
                terminal = "workspace: unmounted"
            end = time.monotonic() + 90
            while time.monotonic() < end and vm.poll() is None:
                log = serial.read_text(errors="replace") if serial.exists() else ""
                if terminal in log:
                    break
                time.sleep(.2)
            log = serial.read_text(errors="replace")
            assert expected in log and terminal in log and "intel-bootstrap-reset:" not in log, log[-1500:]
            if home:
                if auto:
                    assert "workspace: unmounted; USB writes disabled" in log
                    assert log.count("workspace-log: final=saved") == 1
                    assert "desktop-home: starting deskd" not in log and "Returning to Ubuntu." in log
                if "srvros.usb-network=edimax5" in recipe:
                    assert "air-edimax: adapter=unavailable" in log
                    assert "air-edimax: starting radio" not in log and "Password: " not in log
                assert "srvros.desktop=session" in log and "srvros.trackpad=gestures" in log
            elif observe:
                assert log.count(expected) == 2
                if "gt-desktop-v3" in recipe:
                    assert log.count("intel-desktop-pace: fast=0 slow=0 acks=0 masks=0 polling=0") == 1
                if "gt-desktop-v2" in recipe or "gt-desktop-v3" in recipe:
                    assert recipe.split().count("srvros.trackpad=gestures") == 1
                    assert "srvros.trackpad=gestures" in log
                if "gt-desktop-v" in recipe:
                    assert log.count("intel-desktop: v=1 step=1 sessions=0 frames=0 retired=0 tiles=0 stores=0 invalidations=0") == 1
                    assert "intel-desktop-process:" not in log
                if "gt-bootstrap-scanout-v3" in recipe or "gt-desktop-v" in recipe:
                    assert log.count("intel-progress: step=0 updates=0") == 2
                assert ("reset=0 flip=0 measured=0" if present else "wake=0 reset=0 flip=0") in log
                assert "intel-native-return:" not in log
                assert log.count("intel-entry-check: stage=0") == (2 if entry else 0)
                assert log.count("intel-ring-check: attempts=0 writes=0") == (2 if ring else 0)
                if bcs_idle:
                    assert "air71-preack:" not in log and "Audio 80  " not in log and "air71-crst" not in log and "air71-restart:" not in log and "air71-route" not in log and "air71-codec:" not in log and "air71-power:" not in log
                    assert "air71-transition:" not in log and "air71-post-" not in log
                if wake:
                    assert log.count("intel-wake-check: grants=0 maps=0 retired=0") == 2
                    assert "intel-wake-census-row:" not in log
                assert ("saved=yes unmounted=yes" if helper else "saved=NO unmounted=NO") in log
            else:
                assert "input: ps2_" not in log
            if recipe == RECIPE:
                if helper:
                    assert log.count("intel-efi-exit: transferred=1 gpu_grant=0") == 1, [
                        x for x in log.splitlines() if "efi-" in x or "error" in x]
                else:
                    assert "intel-efi-exit:" not in log and "intel-efi-import: status=absent" in log
                assert "intel-efi-import:" in log and "intel-display-observe:" in log, log[-1100:]
            if stage:
                review = BUILD / "review" / RELEASE
                review.mkdir(parents=True, exist_ok=True)
                (review / ("handoff.log" if helper else "direct.log")).write_text(log)
            print("PASS Q35", "AIRBOOT" if helper else "direct Limine", expected)
        finally:
            if vm.poll() is None:
                vm.terminate()
    if observe:
        blobs = [subprocess.check_output(["mtype", "-i", f"{disk}@@1048576", f"::/EFI/srvros/{name}"])
                 for name in (trace.GRUB, trace.PROBE)]
        nonce = trace.decode(progress[trace.GRUB], progress[trace.PROBE], RELEASE)["nonce"]
        result = trace.decode(*blobs, RELEASE, nonce)
        if helper:
            assert result["grub"] == "loaded" and result["probe"] == dict(
                entered=10, locate=0, allocate=0, capture=0, install=0), result
        else:
            assert result["grub"] == "load-failed" and not result["probe"], result
        if helper or home:
            verify_saved(root, expected, "gt-desktop-v" in recipe, battery, survey=survey)
        if stage:
            (review / ("efi-helper.json" if helper else "efi-fallback.json")).write_text(
                json.dumps(result, indent=2) + "\n")
        print("PASS persisted trace", result["grub"], "USB saved" if helper or home else "missing USB halted")


if __name__ == "__main__":
    combined = boot.AIR71_HOME + "v54-desktop-6ada85bb"
    services_profile = boot.AIR71_HOME + "v55-desktop-6ada85bb"
    keys_profile = boot.AIR71_HOME + "v55-keys-desktop-6ada85bb"
    range_profile = boot.AIR71_HOME + "v55-range-desktop-6ada85bb"
    if sys.argv[1:] in (["--air71-range-model"], ["--air71-battery-model"], ["--air71-services-model"], ["--air71-keylight-model"]):
        if sys.argv[1] == "--air71-range-model":
            combined = range_profile
        if sys.argv[1] == "--air71-keylight-model":
            combined = keys_profile
        if sys.argv[1] == "--air71-services-model":
            combined = services_profile
        RECIPE = boot.limine_config(RELEASE, combined).split("cmdline: ")[1].splitlines()[0]
        with tempfile.TemporaryDirectory(prefix="home-model-") as tmp:
            run_battery_model(Path(tmp), RECIPE)
        sys.exit(0)
    check_usb = len(sys.argv) == 4 and sys.argv[1] == "--release" and sys.argv[3] == "--usb-hotplug"
    if check_usb or (len(sys.argv) == 3 and sys.argv[1] == "--release"):
        RELEASE = sys.argv[2]
        if not boot.RELEASE_RE.fullmatch(RELEASE):
            raise ValueError("Invalid release")
        stage = boot.STAGE / RELEASE
        manifest = boot.verify(stage, RELEASE)
        if not manifest["config_version"].startswith((*boot.AIR_HOME_PREFIXES, boot.AIR_SCANOUT, boot.AIR_PROGRESS, boot.AIR_PRESENT, boot.AIR_OBSERVER, boot.AIR_RING_CHECK, boot.AIR_ENTRY_CHECK, boot.AIR_WAKE_CHECK)):
            raise ValueError("Expected a scanout or handoff observation release")
        RECIPE = (stage / "limine.conf").read_text().split("cmdline: ", 1)[1].splitlines()[0]
        present = manifest["config_version"].startswith((boot.AIR_PROGRESS, boot.AIR_PRESENT))
        observer = manifest["config_version"].startswith((boot.AIR_OBSERVER, boot.AIR_RING_CHECK, boot.AIR_ENTRY_CHECK, boot.AIR_WAKE_CHECK))
        home = manifest["config_version"].startswith(boot.AIR_HOME_PREFIXES)
        if check_usb and (not home or "srvros.bcm4360=" in RECIPE or "srvros.usb-network=edimax5" in RECIPE):
            raise ValueError("Use an ordinary offline Home release for USB testing")
        if home and "srvros.battery=on" in RECIPE and manifest["config_version"] not in (combined, services_profile, keys_profile, range_profile, boot.AIR71_CONNECTED+"v22-desktop-6ada85bb", boot.AIR71_DAILY+"v22-desktop-6ada85bb", boot.AIR71_SAVED+"v22-desktop-6ada85bb", boot.AIR71_SAVEDCHECK+"v22-desktop-6ada85bb"):
            raise ValueError("The physical battery provider needs a supported ACPI machine")
        for handoff in (True, False):
            with tempfile.TemporaryDirectory(prefix="scanout-stage-") as tmp:
                run(Path(tmp), RECIPE, HOME if home else PRESENT if present else OBSERVER if observer else HALT,
                    helper=handoff, stage=stage, usb_hotplug=check_usb)
        assert boot.verify(stage, RELEASE) == manifest
        (BUILD / "review" / RELEASE / ("observer.json" if observer else "scanout.json")).write_text(json.dumps(dict(
            release=RELEASE, manifest=boot.digest(stage / "manifest.json"),
            handoff=True, direct=True), indent=2) + "\n")
        print("PASS exact early release", RELEASE)
        sys.exit(0)
    if len(sys.argv) == 3 and sys.argv[1] == "--host-handoff":
        for fault in range(17):
            subprocess.run([sys.argv[2], RECIPE, str(fault)], check=True)
        print("PASS observation stops, token cleanup and retained-state refusals")
        sys.exit(0)
    if len(sys.argv) == 3 and sys.argv[1] == "--host":
        for fault in range(17):
            subprocess.run([sys.argv[2], RECIPE, str(fault)], check=True)
        print("PASS early boot sequence and 16 refusals")
        sys.exit(0)
    verdict = OBSERVER if KERNEL in ("intel-gt-handoff", "intel-gt-wake-check", "intel-gt-entry-check", "intel-gt-ring-check") else HALT
    if KERNEL == "intel-gt-scanout":
        verdict = PRESENT
        for stale in ("scanout-v1", "scanout-v2", "ring-check-v1"):
            with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
                run(Path(tmp), RECIPE.replace("scanout-v3", stale), "intel-early: refused boot profile")
    if KERNEL in ("intel-gt-wake-check", "intel-gt-entry-check", "intel-gt-ring-check"):
        with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
            run(Path(tmp), RECIPE.replace(KERNEL.removeprefix("intel-gt-") + "-v1", "scanout-v1"), "intel-early: refused boot profile")
    if KERNEL == "intel-gt-ring-check":
        with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
            run(Path(tmp), RECIPE.replace("ring-check-v1", "entry-check-v1"), "intel-early: refused boot profile")
    for args, expected in ((RECIPE, verdict),
                          (RECIPE + " srvros.intel-park=rc6-drain-v1", "intel-early: refused boot profile")):
        with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
            run(Path(tmp), args, expected)
    with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
        run(Path(tmp), RECIPE, verdict, helper=False)
