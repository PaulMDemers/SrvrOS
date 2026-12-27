"""Exercise Air7,2 Home with a disposable SSD and an independent USB workspace."""
import argparse
import os
import re
import tarfile
from pathlib import Path
import shutil
import subprocess
import tempfile

import hardware_boot as boot
from air72_ssd_smoke import BUILD, ROOT, digest, fixture
from air72_ssd_write_smoke import check_attributes, debug, partition, protected, set_fields
from desktop_foundation_smoke import QMP
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture, check_clean_image
from hardware_boot_smoke import wait_for
from test_intel_gt_early_q35 import workspace


def check_text_receipt(record, token, uid, gid):
    """Require two real editor lifetimes and both completed file jobs."""
    path = f"/internal/home/paul/srvros-files-{token}/text.txt"
    steps = re.findall(rb"desktop-ssd: Files input step=(\d+) action=([^\n]+?) menu=", record)
    if steps != [(b"1", b"Home"), (b"2", b"Open selected item")] * 2:
        raise RuntimeError(f"Unexpected Files input: {steps}")
    log = record.decode(errors="replace").replace("\r", "")
    edits = re.findall(r"^desktop-ssd: Text edit=(\d+) pid=(\d+) path=(.+)$", log, re.M)
    if ([(n, name) for n, _, name in edits] != [("1", path), ("2", path)] or
            len({pid for _, pid, _ in edits if int(pid)}) != 2):
        raise RuntimeError(f"Expected two separate Text launches from Files: {edits}")
    opened = "desktools: file-result role=text op=1 status=0 bytes="
    saved = "desktools: file-result role=text op=2 status=0 bytes=0"
    # SrvrOS exposes a VFS identifier. Check it across both Text processes.
    # The on-disk ext4 inode is checked separately before and after the VM.
    first = re.search(r"^desktop-ssd: checked text\.txt .*? inode=([1-9]\d*) bytes=35$", log, re.M)
    if not first:
        raise RuntimeError("Missing initial Text identity")
    inode = first[1]
    checked = f"desktop-ssd: checked text.txt uid={uid} gid={gid} mode=0600 inode={inode} bytes="
    if log.count("file-result role=text ") != 4 or log.count("desktop-ssd: checked text.txt ") != 5:
        raise RuntimeError("Unexpected Text job or readback count")
    expected = [checked + "35"]
    for n, before, after in [(1, 35, 42), (2, 42, 48)]:
        expected += ["desktop-ssd: Files input step=2 action=Open selected item ",
                     opened + str(before), checked + str(before), f"desktop-ssd: Text edit={n} ",
                     f"desktop-ssd: Text Save={n}", saved, checked + str(after),
                     f"desktop-ssd: Text verified={n}", "desktools: exited role=text failure=0"]
    expected += ["desktop-ssd: result=PASS reaped=3 errors=0", "air72-ssd: stopped"]
    for step in expected:
        _, found, log = log.partition(step)
        if not found:
            raise RuntimeError(f"Missing or out-of-order Text step: {step}")


def trial(root, disk, browse, *, data=False, token=None, conflict=False, permissions=False, text=False):
    release = "7211223344556677"
    config = boot.limine_config(release, boot.AIR_HOME + "v22-desktop-72ab1234")
    recipe = next(line.split("cmdline: ", 1)[1] for line in config.splitlines() if "cmdline: " in line)
    workspace(root, recipe)
    ram = BUILD / "initramfs.tar"
    if browse:
        ram = Path(shutil.copyfile(ram, root / "trial.tar"))
        if data:
            boot.add_home_guide(ram, b"Ubuntu ext4 rw\n", "Home-ssd-rw")
            if token:
                boot.add_home_guide(ram, token.encode(), "Home-ssd-files")
        else:
            boot.add_home_guide(ram, b"Files\n", "Home-ssd-check")
    iso = build_iso(str(ROOT), str(root), 1280, 800, os.environ.copy(),
                    BUILD / "air72-ssd-vm/home.elf", ram, recipe, immediate=True)
    model = "APPLE SSD SM0256G" if browse else "OTHER SSD"
    case = "data" if data else "browse" if browse else "refuse"
    if token:
        case = "collision" if conflict else "files"
        if text:
            case = "text-collision" if conflict else "text"
    write = token and not conflict
    review = BUILD / "review"
    review.mkdir(exist_ok=True)
    log = review / f"air72-ssd-home-{case}.log"
    log.unlink(missing_ok=True)
    if write or text:
        folder = f"/home/paul/srvros-files-{token}"
        ubuntu = root / "ubuntu"
        partition(disk, ubuntu)
        name = "text.txt" if text else "source.txt"
        if text:
            set_fields(disk, ubuntu, folder, uid=1001, gid=1002)
        set_fields(disk, ubuntu, f"{folder}/{name}", uid=1001, gid=1002)
        if permissions:
            set_fields(disk, ubuntu, f"{folder}/z-mode.txt", uid=1001, gid=1002)
            executable = check_attributes(ubuntu, f"{folder}/z-mode.txt", 1001, 1002, 0o751)
        original = check_attributes(ubuntu, f"{folder}/{name}", 1001, 1002, 0o600)
    before = protected(disk) if write else digest(disk)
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
                if data and not token:
                    wait_for(log, lambda s: "files-location path=/internal " in s, vm, 45)
                if (data and not token) or not browse:
                    ui.call("human-monitor-command", {"command-line": "sendkey ctrl-alt-esc"})
                wait_for(log, lambda s: "workspace-log: final=saved" in s, vm, 165)
                stats = next(d["stats"] for d in ui.call("query-blockstats") if d["device"] == "ssd")
                for key in ("wr_operations", "wr_bytes", "flush_operations", "unmap_operations"):
                    if write and key != "unmap_operations":
                        if not stats[key]:
                            raise RuntimeError(f"Missing {key}")
                    elif stats[key]:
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
    if write:
        if protected(disk) != before:
            raise RuntimeError("Write outside Ubuntu partition")
        partition(disk, ubuntu)
        subprocess.run(["e2fsck", "-fn", ubuntu], check=True)
        if check_attributes(ubuntu, f"{folder}/{name}", 1001, 1002, 0o600) != original:
            raise RuntimeError("Source inode changed")
    if write and text:
        expected = f"SrvrOS Text trial {token}\nedited\nagain\n".encode()
        output = subprocess.check_output(["debugfs", "-R", f"cat {folder}/text.txt", ubuntu])
        if output != expected:
            raise RuntimeError("Unexpected Text document on disk")
    elif write:
        duplicate = check_attributes(ubuntu, f"{folder}/verified.txt", 0, 0, 0o600)
        if permissions:
            ids = {original, duplicate}
            for name, attrs in (("z-mode.txt", (1001, 1002, 0o751)), ("masked.txt", (0, 0, 0o700)),
                                ("preserved.txt", (1001, 1002, 0o751)), ("replaced.txt", (1001, 1002, 0o600))):
                inode = check_attributes(ubuntu, f"{folder}/{name}", *attrs)
                if inode in ids or (name == "z-mode.txt" and inode != executable):
                    raise RuntimeError(f"Wrong inode for {name}")
                ids.add(inode)
                if debug(ubuntu, f"cat {folder}/{name}") != f"#!/bin/false\n# {token}\n":
                    raise RuntimeError(f"Wrong {name} contents")
        if duplicate == original:
            raise RuntimeError("Duplicate aliases its source")
        for name in ("source.txt", "verified.txt"):
            if debug(ubuntu, f"cat {folder}/{name}") != f"SrvrOS Files trial {token}\n":
                raise RuntimeError(f"Wrong {name} content")
        if "source copy.txt" in debug(ubuntu, f"ls -l {folder}"):
            raise RuntimeError("Temporary duplicate remains")
    elif digest(disk) != before:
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
    if token:
        markers = [release.encode(), b"air72-ssd: mounted /internal type=ext4 mode=rw", b"air72-ssd: stopped"]
        if conflict:
            markers += [b"desktop-ssd: Files fixture refused", b"desktop-ssd: result=FAIL"]
        elif text:
            check_text_receipt(record, token, 1001, 1002)
            markers += [b"desktop-home: returned complete=yes", b"desktools: exited role=files failure=0"]
        else:
            if permissions:
                markers += [b"desktop-ssd: permissions=PASS"]
            # A modal window may be visible before the new parent menu arrives.
            # Require a new revision for each prompt and subsequent action.
            steps = re.findall(rb"desktop-ssd: Files input step=(\d+) [^\n]*? menu=(\d+)", record)
            if [int(step) for step, _ in steps] != list(range(1, 7)):
                raise RuntimeError(f"Missing or repeated Files input: {steps}")
            revisions = [int(revision) for _, revision in steps[1:]]
            if revisions != sorted(set(revisions)):
                raise RuntimeError(f"Stale Files menu: {steps}")
            markers += [b"desktop-home: returned complete=yes", f"files-location path=/internal/home/paul/srvros-files-{token} ".encode(),
                        b"files-prompt operation=7 name=source.txt", b"file-result role=files op=7 status=0 ",
                        b"files-prompt operation=5 name=source copy.txt", b"file-result role=files op=5 status=0 ",
                        f"desktop-ssd: Files opened /internal/home/paul/srvros-files-{token}/verified.txt".encode(),
                        b"file-result role=text op=1 status=0 bytes=36",
                        b"desktop-ssd: result=PASS reaped=2 errors=0"]
    elif data:
        markers += [b"air72-ssd: mounted /internal type=ext4 mode=rw",
                    b"files-location path=/internal ", b"air72-ssd: stopped"]
    elif browse:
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
    status = "verified independent inodes, owners and 0600 modes, clean ext4" if write else "unchanged SSD, zero writes and flushes"
    if write and text:
        status = "two Text saves, reopened, verified bytes and preserved inode, owner and 0600 mode, clean ext4"
    print(f"PASS Home {case}, {status}, clean USB log", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--files-write", action="store_true")
    parser.add_argument("--release")
    options = parser.add_mutually_exclusive_group()
    options.add_argument("--permissions", action="store_true")
    options.add_argument("--text", action="store_true", help="edit and save twice in Text, reopening through Files")
    args = parser.parse_args()
    if args.files_write or args.release or args.permissions or args.text:
        token = "7211223344556677"
        if args.release:
            if not boot.RELEASE_RE.fullmatch(args.release):
                parser.error("Invalid release")
            stage = boot.STAGE / args.release
            boot.verify(stage, args.release)
            with tarfile.open(stage / "initramfs.tar") as image:
                token = image.extractfile("Home-ssd-files").read().decode()
            if not re.fullmatch("[0-9a-f]{16}", token):
                parser.error("Invalid trial token")
        for conflict in (False, True):
            with tempfile.TemporaryDirectory(prefix="air72-files-") as folder:
                tmp = Path(folder)
                ssd = fixture(tmp, data=True, files_token=token, conflict=conflict,
                              permissions=args.permissions, text=args.text)
                trial(tmp, ssd, True, data=True, token=token, conflict=conflict,
                      permissions=args.permissions, text=args.text)
        raise SystemExit
    with tempfile.TemporaryDirectory(prefix="air72-home-") as folder:
        tmp = Path(folder)
        ssd = fixture(tmp, reference=True)
        for browse in (True, False):
            root = tmp / ("browse" if browse else "refuse")
            root.mkdir()
            trial(root, ssd, browse)
