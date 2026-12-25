"""Exercise Air7,2 Home with a disposable SSD and an independent USB workspace."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import hardware_boot as boot
from air72_ssd_smoke import BUILD, ROOT, digest, fixture
from desktop_foundation_smoke import QMP
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture, check_clean_image
from hardware_boot_smoke import wait_for
from test_intel_gt_early_q35 import workspace


def trial(root, disk, browse):
    release = "7211223344556677"
    config = boot.limine_config(release, boot.AIR_HOME + "v22-desktop-72ab1234")
    recipe = next(line.split("cmdline: ", 1)[1] for line in config.splitlines() if "cmdline: " in line)
    workspace(root, recipe)
    ram = BUILD / "initramfs.tar"
    if browse:
        ram = Path(shutil.copyfile(ram, root / "trial.tar"))
        boot.add_home_guide(ram, b"Files\n", "Home-ssd-check")
    iso = build_iso(str(ROOT), str(root), 1280, 800, os.environ.copy(),
                    BUILD / "air72-ssd-vm/home.elf", ram, recipe, immediate=True)
    model = "APPLE SSD SM0256G" if browse else "OTHER SSD"
    case = "browse" if browse else "refuse"
    review = BUILD / "review"
    review.mkdir(exist_ok=True)
    log = review / f"air72-ssd-home-{case}.log"
    log.unlink(missing_ok=True)
    before = digest(disk)
    cmd = ["qemu-system-x86_64", "-M", "q35", "-m", "2048", "-cdrom", iso,
           "-drive", f"if=pflash,format=raw,readonly=on,file={os.environ['OVMF_CODE']}",
           "-boot", "d", "-display", "none", "-monitor", "none", "-nic", "none", "-no-reboot",
           "-serial", f"file:{log}", "-qmp", f"unix:{root / 'qmp'},server=on,wait=off",
           "-device", "qemu-xhci", "-device", "usb-kbd",
           "-drive", f"if=none,id=work,file={root / 'stick.img'},format=raw", "-device", "usb-storage,drive=work",
           "-drive", f"if=none,id=ssd,file={disk},format=raw",
           "-device", f"ide-hd,drive=ssd,bus=ide.0,model={model},logical_block_size=512,physical_block_size=4096"]
    with subprocess.Popen(cmd) as vm:
        try:
            wait_for(log, lambda s: "deskd: ready;" in s, vm, 90)
            ui = QMP(root / "qmp")
            try:
                if not browse:
                    ui.call("human-monitor-command", {"command-line": "sendkey ctrl-alt-esc"})
                wait_for(log, lambda s: "workspace-log: final=saved" in s, vm, 165)
                stats = next(d["stats"] for d in ui.call("query-blockstats") if d["device"] == "ssd")
                for key in ("wr_operations", "wr_bytes", "flush_operations", "unmap_operations"):
                    if stats[key]:
                        raise RuntimeError(f"Unexpected {key}: {stats[key]}")
                for key in "reboot":
                    ui.key(key)
                ui.call("human-monitor-command", {"command-line": "sendkey ret"})
                if vm.wait(timeout=30):
                    raise RuntimeError("Guest reboot failed")
            finally:
                ui.stream.close()
                ui.sock.close()
        finally:
            if vm.poll() is None:
                vm.terminate()
    if digest(disk) != before:
        raise RuntimeError("SSD changed")
    volume = root / "volume.exfat"
    with (root / "stick.img").open("rb") as stream:
        stream.seek(2048 * 512)
        volume.write_bytes(stream.read())
    check_clean_image(volume)
    fs = ExfatFixture(volume.read_bytes())
    base = "srvros-work/Logs"
    session, = [n for n, _ in fs.entries(fs.read(base)) if n.startswith("session-")]
    record = fs.read(f"{base}/{session}/exit.log")
    (review / f"air72-ssd-home-{case}-exit.log").write_bytes(record)
    markers = [release.encode(), b"desktop-home: returned complete=yes"]
    if browse:
        markers += [b"air72-ssd: mounted /ssd type=ext4 mode=ro", b"files-navigation: step=5",
                    b"step=2 offset=256", b"path=/ssd/usr/share/common-licenses",
                    b"file-result role=text op=1 status=0 bytes=7652",
                    b"desktop-ssd: result=PASS reaped=2 errors=0", b"air72-ssd: stopped"]
    else:
        markers += [b"air72-ssd: refused phase=identify", b"continuing Home without internal storage"]
        if b"mounted /ssd" in record or b"desktop-ssd:" in record:
            raise RuntimeError("Unexpected SSD desktop")
    for marker in markers:
        if marker not in record:
            raise RuntimeError(f"Missing {marker!r} in {case} USB log")
    print(f"PASS Home {case}, unchanged SSD, zero writes and flushes, clean USB log", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="air72-home-") as folder:
        tmp = Path(folder)
        ssd = fixture(tmp, reference=True)
        for browse in (True, False):
            root = tmp / ("browse" if browse else "refuse")
            root.mkdir()
            trial(root, ssd, browse)
