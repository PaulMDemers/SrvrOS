"""Boot the isolated early kernel on a disposable, non-Air OVMF machine."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

import hardware_boot as boot
from hardware_boot_smoke import make_disk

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
    RECIPE = RECIPE.replace("gt-bootstrap-early-v1", "gt-bootstrap-scanout-v1")


def run(root, recipe, expected, helper=True, stage=None):
    if stage is None:
        (root / "loader").mkdir()
        for path, src in (("srvros.elf", f"{KERNEL}/srvros.elf"),
                          ("initramfs.tar", "intel-gt-scanout/initramfs.tar" if KERNEL == "intel-gt-scanout" else "initramfs.tar"),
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
                    boot.grub_config("5352-5652", RELEASE, handoff_releases=(RELEASE,) if helper else ()).replace(
                        "set timeout=5", "set timeout=0"))
    loader = root / "BOOTX64.EFI"
    subprocess.run(["grub-mkstandalone", "-O", "x86_64-efi", "--locales=", "--fonts=",
                    "--modules=part_gpt fat chain search search_fs_uuid normal serial terminal",
                    "-o", loader, f"boot/grub/grub.cfg={grub}"], check=True)
    disk, serial = root / "esp.img", root / "serial"
    make_disk(disk, loader, stage or root, RELEASE)
    with subprocess.Popen([os.getenv("QEMU", "qemu-system-x86_64"), "-M", "q35,accel=tcg",
                           "-m", "2G", "-drive", f"if=pflash,format=raw,readonly=on,file={os.environ['OVMF_CODE']}",
                           "-drive", f"format=raw,file={disk}", "-serial", f"file:{serial}",
                           "-display", "none", "-monitor", "none", "-no-reboot", "-nic", "none"]) as vm:
        try:
            end = time.monotonic() + 90
            while time.monotonic() < end and vm.poll() is None:
                log = serial.read_text(errors="replace") if serial.exists() else ""
                if "intel-early:" in log:
                    break
                time.sleep(.2)
            log = serial.read_text(errors="replace")
            assert expected in log and "intel-bootstrap-reset:" not in log and "input: ps2_" not in log, log[-1100:]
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


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--release":
        RELEASE = sys.argv[2]
        if not boot.RELEASE_RE.fullmatch(RELEASE):
            raise ValueError("Invalid release")
        stage = boot.STAGE / RELEASE
        manifest = boot.verify(stage, RELEASE)
        if not manifest["config_version"].startswith(boot.AIR_SCANOUT):
            raise ValueError("Expected a native scanout release")
        RECIPE = (stage / "limine.conf").read_text().split("cmdline: ", 1)[1].splitlines()[0]
        for handoff in (True, False):
            with tempfile.TemporaryDirectory(prefix="scanout-stage-") as tmp:
                run(Path(tmp), RECIPE, "intel-early: halted before console or device drivers",
                    helper=handoff, stage=stage)
        assert boot.verify(stage, RELEASE) == manifest
        (BUILD / "review" / RELEASE / "scanout.json").write_text(json.dumps(dict(
            release=RELEASE, manifest=boot.digest(stage / "manifest.json"),
            handoff=True, direct=True), indent=2) + "\n")
        print("PASS exact scanout release", RELEASE)
        sys.exit(0)
    if len(sys.argv) == 3 and sys.argv[1] == "--host":
        for fault in range(17):
            subprocess.run([sys.argv[2], RECIPE, str(fault)], check=True)
        print("PASS early boot sequence and 16 refusals")
        sys.exit(0)
    for args, verdict in ((RECIPE, "intel-early: halted before console or device drivers"),
                          (RECIPE + " srvros.intel-park=rc6-drain-v1", "intel-early: refused boot profile")):
        with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
            run(Path(tmp), args, verdict)
    with tempfile.TemporaryDirectory(prefix="early-air-") as tmp:
        run(Path(tmp), RECIPE, "intel-early: halted before console or device drivers", helper=False)
