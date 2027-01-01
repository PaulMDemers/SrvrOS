#!/usr/bin/env python3
"""Verify a firmware wake with a parked USB workspace in an isolated Q35 guest."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import time

import hardware_boot as boot
from desktop_foundation_smoke import QMP
from ehci_trial_smoke import desktop_workspace_image, read_workspace
from hardware_boot_smoke import make_disk, wait_for
from uefi_usb_smoke import default_ovmf_path, has_fatal_exception


def monitor_io(monitor, command):
    return monitor.call("human-monitor-command", {"command-line": command})


def alarm_second(monitor):
    monitor_io(monitor, "o /b 0x70 0x01")
    readback = monitor_io(monitor, "i /b 0x71")
    return int(readback.rsplit("=", 1)[1], 16)


def check_alarm_reset(qemu, socket):
    command = [qemu, "-machine", "q35,accel=tcg", "-display", "none", "-nodefaults", "-S",
               "-qmp", f"unix:{socket},server=on,wait=off"]
    with subprocess.Popen(command, stderr=subprocess.DEVNULL) as vm:
        monitor = None
        try:
            monitor = QMP(socket)
            for value in (0x46, 0x00):
                monitor_io(monitor, "o /b 0x70 0x01")
                monitor_io(monitor, f"o /b 0x71 {value:#04x}")
                assert alarm_second(monitor) == value
                monitor.call("system_reset")
                assert alarm_second(monitor) == value
        finally:
            if monitor:
                monitor.stream.close()
                monitor.sock.close()
            if vm.poll() is None:
                vm.terminate()
                vm.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--iasl", default="iasl")
    parser.add_argument("--ovmf", type=Path, default=Path(default_ovmf_path()))
    args = parser.parse_args()
    build = boot.ROOT / "build"
    parent = build / "review"
    parent.mkdir(parents=True, exist_ok=True)
    logs = Path(tempfile.mkdtemp(prefix="q35-s3-", dir=parent))
    serial = logs / "serial.log"
    post = logs / "post.bin"
    kernel = build / "kernel/srvros.elf"
    digest = hashlib.sha256(kernel.read_bytes()).hexdigest()
    release = digest[:16]
    print(f"s3-fixture: evidence directory {logs}", flush=True)

    with tempfile.TemporaryDirectory(prefix="q35-s3-") as work:
        work = Path(work)
        payload = work / "payload"
        loader_dir = payload / "loader"
        loader_dir.mkdir(parents=True)
        loader = loader_dir / "BOOTX64.EFI"
        shutil.copyfile(build / "limine-binary/BOOTX64.EFI", loader)
        shutil.copyfile(kernel, payload / "srvros.elf")
        fixture = boot.ROOT / "tools/fixtures/acpi/pnot-s3.asl"
        compiled = subprocess.run([args.iasl, "-p", str(work / "pnot-fixture"), str(fixture)],
                                  capture_output=True, text=True)
        (logs / "pnot-iasl.log").write_text(compiled.stdout + compiled.stderr)
        compiled.check_returncode()
        with tarfile.open(payload / "initramfs.tar", "w", format=tarfile.USTAR_FORMAT) as image:
            image.add(work / "pnot-fixture.aml", arcname="pnot-fixture.aml")
        config = boot.limine_config(release, boot.CONFIG_VERSION).replace(
            "cmdline: srvros.storage=ram", "cmdline: srvros.storage=ram srvros.s3=q35-fixture")
        for directory in (payload, loader_dir):
            (directory / "limine.conf").write_text(config)
        (payload / "manifest.json").write_text(json.dumps({
            "sha256": {name: boot.digest(payload / name) for name in boot.FILES}
        }))
        disk = work / "esp.img"
        make_disk(disk, loader, payload, release, {"limine.conf": config.encode()})
        stick, volume = desktop_workspace_image(work, "53525733", sample_files=798)
        qmp = work / "qmp.sock"
        command = [args.qemu, "-machine", "q35,accel=tcg", "-global", "ICH9-LPC.disable_s3=0",
                   "-smp", "1", "-m", "2G", "-nic", "none", "-display", "none", "-no-reboot",
                   "-drive", f"if=pflash,format=raw,readonly=on,file={args.ovmf}",
                   "-drive", f"format=raw,file={disk}", "-serial", f"file:{serial}",
                   "-chardev", f"file,id=s3post,path={post}",
                   "-device", "isa-debugcon,iobase=0x80,chardev=s3post",
                   "-device", "qemu-xhci,id=xhci", "-drive", f"if=none,id=stick,format=raw,file={stick}",
                   "-device", "usb-storage,drive=stick,bus=xhci.0,serial=Q35SleepDisk001",
                   "-qmp", f"unix:{qmp},server=on,wait=off", "-monitor", "none",
                   "-d", "cpu_reset", "-D", str(logs / "cpu-reset.log")]
        with (logs / "qemu.log").open("w") as diagnostics:
            vm = subprocess.Popen(command, stdout=diagnostics, stderr=diagnostics)
            try:
                monitor = QMP(qmp)
                try:
                    wait_for(serial, lambda log: "s3-fixture: enter vector=" in log or "s3-fixture: refused" in log, vm, 45)
                    first = serial.read_text(errors="replace")
                    assert first.index("q35-s3-usb: checkpoint=1 unowned_replace_refused=1") < first.index(
                        "workspace: unmounted; USB writes disabled") < first.index(
                        "xhci-sleep: idle=1 halted=1 master_off=1") < first.index("s3-fixture: enter vector=")
                    assert "xhci-reset:" not in first and "Q35SleepDisk001" not in first
                    assert "s3-private: damaged_rejected=1 retired=1" in first
                    entered = re.search(r"^s3-fixture: enter vector=(0x[0-9a-f]+) root=(0x[0-9a-f]+)$", first, re.M)
                    assert entered, first.splitlines()[-4:]
                    assert "s3-fixture: root_admission=1" in first
                    assert first.count("usb-storage: usb0 ") == 1
                    assert first.index("usb-storage: usb0 ") < first.index("q35-s3-usb: mounted=1") < first.index(
                        "q35-s3-usb: checkpoint=1")
                    for _ in range(100):
                        if monitor.call("query-status")["status"] == "suspended":
                            break
                        time.sleep(0.1)
                    else:
                        raise RuntimeError("QEMU did not enter suspended state")
                    before_wake = post.read_bytes()
                    assert before_wake.endswith(b"\xa0"), before_wake[-32:]
                    plan = re.search(
                        r"^s3-rtc: .* tag_base=(0x[0-9a-f]+) post_tag_base=(0x[0-9a-f]+) "
                        r"wak_tag_base=(0x[0-9a-f]+) access_tag_base=(0x[0-9a-f]+) "
                        r"gnvs_tag_base=(0x[0-9a-f]+) layout=pnot-tcnt$", first, re.M)
                    assert plan and alarm_second(monitor) == (int(plan[1], 16) | 1)
                    print("s3-fixture: QMP observed suspended; triggering wake", flush=True)
                    (logs / "pci-suspended.json").write_text(json.dumps(monitor.call("query-pci"), indent=2) + "\n")
                    monitor.call("system_wakeup")
                    wait_for(serial, lambda s: "q35-s3-input: attach keyboard" in s, vm, 30)
                    monitor.call("device_add", {"driver": "usb-kbd", "bus": "xhci.0", "id": "wake-keys"})
                    wait_for(serial, lambda s: "q35-s3-input: keyboard ready" in s, vm, 10)
                    monitor.call("send-key", {"keys": [{"type": "qcode", "data": "a"}], "hold-time": 100})
                    final = wait_for(serial, lambda log: "q35-s3-usb: saved=" in log or
                                     "q35-s3-usb: bar_restored=0" in log, vm, 30)
                    pat = re.search(r"^s3-fixture: pat_saved=(0x[0-9a-f]+) pat_firmware=(0x[0-9a-f]+) "
                                    r"pat_resumed=(0x[0-9a-f]+) pat_restored=1$", final, re.M)
                    assert pat and int(pat[1], 16) == int(pat[3], 16) != int(pat[2], 16)
                    rehearsal = re.findall(
                        r"^s3-rehearsal: low=(0x[0-9a-f]+) private=(0x[0-9a-f]+) kernel=(0x[0-9a-f]+) "
                        r"bytes=([0-9]+) readback=1 retired=1 facs_same=1 sleep=0$", first, re.M)
                    assert len(rehearsal) == 1
                    dispatch = re.findall(
                        r"^s3-dispatch: private=(0x[0-9a-f]+) observed=(0x[0-9a-f]+) kernel=(0x[0-9a-f]+) "
                        r"pm1=(0x[0-9a-f]+) lid=0x0+ returned=1 sleep=0$", first, re.M)
                    assert len(dispatch) == 1 and dispatch[0][0] == dispatch[0][1]
                    assert dispatch[0][2] == rehearsal[0][2] and int(dispatch[0][3], 16) < 65535
                    assert first.index("s3-rehearsal:") < first.index("s3-dispatch:") < first.index("s3-vector:")
                    vectors = [line for line in first.splitlines() if line.startswith("s3-vector")]
                    assert vectors == [f"s3-vector: low={rehearsal[0][0]} published=1 checked=1 "
                                       "withdrawn=1 retired=1 facs_same=1 sleep=0"]
                    assert first.index("s3-rehearsal:") < first.index(vectors[0]) < first.index("s3-fixture: enter")
                    low, private, kernel, size = (int(x, 0) for x in rehearsal[0])
                    assert 0x10000 <= low < 0xa0000 and 0 < private <= 0xffffffff and 0 < size <= 4096
                    assert len({low, private, kernel}) == 3 and not (low | private | kernel) % 4096
                    resumed = re.findall(r"^s3-private: expected=(0x[0-9a-f]+) observed=(0x[0-9a-f]+) retired=1$",
                                         final, re.M)
                    assert len(resumed) == 1 and resumed[0][0] == resumed[0][1]
                    assert entered[2] == resumed[0][0] and int(entered[2], 0) not in (0, kernel)
                    assert int(entered[1], 0) == low
                    assert "s3-fixture: resumed=1 vector_restored=1 page_retired=1 result=PASS" in final
                    baseline = re.findall(r"^q35-s3-baseline: initial=(0x[0-9a-f]+) clean=(0x[0-9a-f]+) ready=1$", final, re.M)
                    assert len(baseline) == 1
                    prior, clean = (int(value, 16) for value in baseline[0])
                    assert prior < 0xffff and not prior & 0x100 and clean == prior & ~0x8000
                    status = re.findall(r"^q35-s3-status: pm1=(0x[0-9a-f]+) lid=0$", final, re.M)
                    assert len(status)==1 and 0x8000 <= int(status[0],16) < 0xffff
                    assert "s3-fixture: retained_root=1 runtime_clock=1" in final
                    assert "s3-interrupts: pic_restored=1 lapic_restored=1 timer_restored=1 debug_restored=1" in final
                    assert final.count("s3-interrupts: timer_delivered=1") == 3
                    assert final.count("s3-runtime: clock=1 interrupts=1 ticks=1") == 1
                    assert final.count("usb-storage: usb0 ") == 1
                    assert "s3-fixture: rtc_stack_marker=1 rtc_alarm_restored=1" in final
                    assert "s3-fixture: rtc_post_group=1" in final
                    assert "s3-fixture: rtc_wak_group=1" in final
                    assert "s3-fixture: rtc_access_group=1" in final
                    assert "s3-fixture: rtc_gnvs_group=1" in final
                    assert "s3-fixture: rtc_pnot_sequence=1" in final
                    assert final.count("s3-fixture: pnot_aml_status=no error clean=1") == 2
                    assert "s3-fixture: aml_reopened=1" in final
                    delay = re.search(r"early-sleep ms=100 elapsed_us=(\d+) complete=1", final)
                    assert delay and int(delay[1]) >= 100000
                    if "q35-s3-usb: saved=1 retired=1" not in final and vm.poll() is None:
                        (logs / "pci-woken.json").write_text(json.dumps(monitor.call("query-pci"), indent=2) + "\n")
                    assert "q35-s3-usb: saved=1 retired=1" in final
                    wake_posts = post.read_bytes()[len(before_wake):]
                    offset = 0
                    for checkpoint in (b"\xa1", b"\xa2", b"\xa3", b"\xa4"):
                        offset = wake_posts.index(checkpoint, offset) + 1
                    assert final.count("srvros: entering kernel") == 1 and not has_fatal_exception(final)
                    assert vm.wait(timeout=10) == 0
                finally:
                    monitor.stream.close()
                    monitor.sock.close()
            finally:
                if vm.poll() is None:
                    vm.kill()
                    vm.wait()
        image = read_workspace(stick, volume)
        assert image.read("srvros-work/anchor.txt") == b"workspace anchor\n"
        assert image.read("srvros-work/sample-0797.txt") == b"sample\n"
        report = image.read("srvros-work/ehci-lidstate-0000000000000033.txt")
        assert b"q35-s3-usb: checkpoint=1 unowned_replace_refused=1" in report
        assert b"s3-fixture: resumed=1" in report and b"q35-s3-usb: bar_restored=1" in report
        assert report.count(b"s3-isolated: anchored=1 result=3 parked=1 paused=1") == 1
        assert b"s3-fixture: retained_root=1 runtime_clock=1" in report
        assert b"s3-interrupts: timer_delivered=1" in report
        assert b"s3-private: damaged_rejected=1 retired=1" in report
        assert b"readback=1 retired=1 facs_same=1 sleep=0" in report
        assert report.count(vectors[0].encode()) == 1
        assert ("s3-private: expected=%s observed=%s retired=1" % resumed[0]).encode() in report
        assert b"s3-fixture: rtc_stack_marker=1 rtc_alarm_restored=1" in report
        assert b"s3-fixture: rtc_post_group=1" in report
        assert b"s3-fixture: rtc_wak_group=1" in report
        assert b"s3-fixture: rtc_access_group=1" in report
        assert b"s3-fixture: rtc_gnvs_group=1" in report
        assert b"s3-fixture: rtc_pnot_sequence=1" in report
        assert b"s3-fixture: aml_reopened=1" in report
        base_line = ("q35-s3-baseline: initial=%s clean=%s ready=1" % baseline[0]).encode()
        wake_line = ("q35-s3-status: pm1=%s lid=0" % status[0]).encode()
        assert report.count(base_line) == report.count(wake_line) == 1
        assert report.count(b"xhci-media: port=1 speed=4 packet=1024/1024") == 1
        receipt = image.read("srvros-work/wake.log")
        assert report.startswith(receipt) and receipt.count(b"s3-receipt: ") == 1
        assert re.search(rb"s3-receipt: startup_bytes=[1-9][0-9]* parked=1 inspected=1 reopened=1\n$", receipt)
        assert b"q35-s3-usb: mounted=1" in report
        inspection = report.split(b"xhci-reset-command: fresh=1 completion=1 dispatch=0", 1)[1].split(
            b"q35-s3-usb: parked_inspection=1", 1)[0]
        assert inspection.count(b"exfat: mounted /work ") == inspection.count(b"exfat: unmounted /work ") == 1
        assert inspection.index(b"files=802 ") < inspection.index(b"exfat: unmounted /work ")
        assert b"workspace: ready" not in inspection
        assert report.count(b"xhci-reset:") == 1 and b"Q35SleepDisk001" not in report
        assert report.count(b"xhci-state:") == 2 and b"xhci-reader:" not in report
        assert report.index(b"xhci-state: ports=1 stopped=3 saved=1") < report.index(
            b"xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1") < report.index(
            b"s3-irq: parked=1 ready=1 stopped=1") < report.index(
            b"s3-irq: unparked=1 pass=1 sleep=0") < report.index(
            base_line) < report.index(b"s3-fixture: enter vector=") < report.index(
            b"s3-fixture: resumed=1") < report.index(wake_line) < report.index(
            b"q35-s3-usb: bar_restored=1") < report.index(
            b"q35-s3-usb: decode=1 master_off=1 halted=1 state_lost=1") < report.index(
            b"xhci-reset-command: fresh=1 completion=1 dispatch=0") < report.index(
            b"q35-s3-usb: parked_inspection=1") < report.index(
            b"s3-receipt: startup_bytes=") < report.index(
            b"q35-s3-usb: receipt_readback=1") < report.index(
            b"xhci-reset-read: result=4 workspace=1") < report.index(
            b"xhci-reset: halted=1 cleared=1 fresh=1 devices=1 port=1 speed=4 "
            b"serial=1 descriptors=1 geometry=1 sector=1") < report.index(
            b"xhci-state: restored=0 command_ring=1 resumed=1") < report.index(
            b"xhci-sleep: held=1 master_restored=1 running=1 noop=1 u0=1 sector_match=1") < report.index(
            b"s3-workspace: same_task=1 generation=2 mounted=1") < report.index(
            b"q35-s3-input: keyboard ready") < report.index(b"q35-s3-input: delivered=1") < report.index(
            b"q35-s3-usb: revoked=1 reopened=1")
        (logs / "q35-s3-final.txt").write_bytes(report)
        check_alarm_reset(args.qemu, work / "reset-qmp.sock")
    receipt = {"result": "PASS", "kernel_sha256": digest, "firmware": str(args.ovmf),
               "suspend_observed": True, "resume_same_boot": True, "wake_page_retired": True,
               "wake_post_checkpoints": ["a0", "a1", "a2", "a3", "a4"],
               "rtc_alarm_marker_on_suspend": True, "rtc_alarm_marker_after_reset": True,
               "rtc_alarm_restored_after_wake": True, "rtc_post_group_verified": True,
               "rtc_wak_group_verified": True, "rtc_access_group_verified": True,
               "rtc_gnvs_group_verified": True,
               "rtc_pnot_sequence_verified": True, "pnot_aml_sleep_us": int(delay[1]),
               "aml_namespace_reopened": True,
               "pat_restore_verified": True, "pat_saved": pat[1], "pat_firmware": pat[2], "pat_resumed": pat[3],
               "root_admission_verified": True, "retained_root_verified": True, "runtime_clock_verified": True,
               "interrupt_delivery_verified": True,
               "pm1_before_sleep": baseline[0][1], "fresh_wake_status": True,
               "early_pm1_status": status[0], "workspace_parked_before_sleep": True, "usb_state_lost": True,
               "receipt_readback": True, "parked_workspace_inspected": True, "inspection_files": 802,
               "disk_identity_revalidated": True, "controller_rebuilt": True,
               "post_wake_usb_report": "q35-s3-final.txt", "wake_checkpoint_replaced": True,
               "keyboard_after_wake": True, "same_workspace_task": True}
    (logs / "result.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(f"s3-fixture: PASS, {logs / 'result.json'}")


if __name__ == "__main__":
    main()
