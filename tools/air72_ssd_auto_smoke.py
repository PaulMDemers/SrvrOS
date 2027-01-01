"""Rehearse the unattended Air SSD workflow with disposable Q35 and exFAT disks."""
import argparse
import os
import re
from pathlib import Path
import struct
import subprocess
import tempfile

import hardware_boot as boot
from air72_ssd_smoke import BUILD, ROOT, digest, fixture
from displayd_resolution_smoke import build_iso
from exfat_test_image import ExfatFixture, check_clean_image


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true")
    parser.add_argument("--release", help="Rehearse this staged profile with the Q35 test controller")
    args = parser.parse_args()
    release = args.release or "7211223344556677"
    volume_id = "72ab1234"
    if args.release:
        if not re.fullmatch("[0-9a-f]{16}", release):
            parser.error("Invalid release")
        manifest = boot.verify(boot.STAGE / release, release)
        profile = boot.AIR72_SSD_RE.fullmatch(manifest["config_version"])
        if not profile or bool(profile["write"]) != args.write:
            parser.error("Wrong SSD profile")
        volume_id = profile["volume"]
    mode = "write-" if args.write else ""
    version = f"ram-usb-v1-air72-ssd-{mode}{volume_id}"
    config = boot.limine_config(release, version)
    command_line = next(line.split("cmdline: ", 1)[1] for line in config.splitlines() if "cmdline: " in line)
    review = BUILD / "review"
    review.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="air72-check-") as folder:
        tmp = Path(folder)
        disk = fixture(tmp, reference=True, data=args.write, trial_marker=release if args.write else None)
        if args.write:
            from air72_ssd_write_smoke import debug, partition, protected
            outside = protected(disk)
        before = digest(disk)
        ram = tmp / "empty.tar"
        ram.write_bytes(boot.EMPTY_INITRAMFS)
        iso = build_iso(str(ROOT), folder, 1280, 800, os.environ.copy(), immediate=True,
                        kernel_path=BUILD / "air72-ssd-vm/srvros.elf", initramfs_path=ram,
                        cmdline=command_line)
        volume = tmp / "workspace.exfat"
        stick = tmp / "stick.img"
        with volume.open("xb") as f:
            f.truncate(128 << 20)
        subprocess.run(["/usr/sbin/mkfs.exfat", "-c", "128K", volume], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["/usr/sbin/tune.exfat", "-I", "0x" + volume_id, volume], check=True, stdout=subprocess.DEVNULL)
        fs = ExfatFixture(volume.read_bytes())
        fs.add_directory_files("srvros-work", {".workspace": f"SRVROS-WORKSPACE-V1 {volume_id}\n".encode()})
        mbr = bytearray(512)
        mbr[450] = 7
        struct.pack_into("<II", mbr, 454, 2048, len(fs.data) // 512)
        mbr[510:] = b"\x55\xaa"
        with stick.open("xb") as f:
            f.write(mbr)
            f.seek(2048 * 512)
            f.write(fs.data)
        command = ["qemu-system-x86_64", "-M", "q35", "-m", "1024", "-cdrom", iso,
                   "-boot", "d", "-display", "none", "-monitor", "none", "-nic", "none",
                   "-no-reboot", "-device", "qemu-xhci",
                   "-drive", f"if=none,id=ssd,file={disk},format=raw",
                   "-device", "ide-hd,drive=ssd,bus=ide.0,model=APPLE SSD SM0256G,logical_block_size=512,physical_block_size=4096"]
        receipt = f"srvros-work/air72-ssd-{release}.log"
        cases = ("write", "existing", "missing", "no-marker", "conflict") if args.write else ("read", "existing", "missing")
        for case in cases:
            if case in ("no-marker", "conflict"):
                root = tmp / case
                root.mkdir()
                disk = fixture(root, reference=True, data=True, trial_marker=release if case == "conflict" else None,
                               conflict=case == "conflict")
                command[command.index("-drive")+1] = f"if=none,id=ssd,file={disk},format=raw"
                before = digest(disk)
                with stick.open("r+b") as f:
                    f.seek(2048 * 512)
                    f.write(fs.data)
            serial = review / f"air72-ssd-auto-{mode}{case}.log"
            usb = [] if case == "missing" else [
                "-drive", f"if=none,id=work,file={stick},format=raw", "-device", "usb-storage,drive=work"]
            subprocess.run(command + ["-serial", f"file:{serial}"] + usb, check=True, timeout=90)
            text = serial.read_text(errors="replace")
            if "reboot: ACPI reset" not in text or (case != "write" and digest(disk) != before):
                raise RuntimeError(f"Guest reset or SSD integrity failed, see {serial}")
            with stick.open("rb") as f:
                f.seek(2048 * 512)
                saved = f.read()
            volume.write_bytes(saved)
            check_clean_image(volume)
            record = ExfatFixture(saved).read(receipt)
            if case == "write":
                original = record
                (review / "air72-ssd-auto-write-receipt.log").write_bytes(record)
                counts = re.search(rb"writes=(\d+) flushes=(\d+) verified=(\d+)", record)
                if (not counts or int(counts[1]) == 0 or counts[1] != counts[3] or int(counts[2]) < int(counts[1])
                        or f"air72-check: release={release} result=PASS".encode() not in record
                        or b"replacement and marker verified" not in record or b"air72-ssd: stopped" not in record
                        or "air72-check: report saved, USB unmounted" not in text or protected(disk) != outside):
                    raise RuntimeError(f"Write trial or partition check failed, see {serial}")
                ubuntu = tmp / "ubuntu"
                partition(disk, ubuntu)
                subprocess.run(["e2fsck", "-fn", ubuntu], check=True)
                path = f"/home/paul/srvros-ssd-{release}"
                if (debug(ubuntu, f"cat {path}/proof.txt") != f"SrvrOS verified {release}\n" or
                        debug(ubuntu, f"cat {path}/allow.txt") != release):
                    raise RuntimeError("Independent SSD file check failed")
                before = digest(disk)
                print("PASS unattended write, clean ext4, proof and marker verified, automatic reset", flush=True)
                continue
            elif case in ("no-marker", "conflict"):
                if (b"result=FAIL" not in record or b"no write requested" not in record or
                        b"writes=0 flushes=0 verified=0" not in record or b"air72-ssd: stopped" not in record):
                    raise RuntimeError(f"Unsafe write admission, see {serial}")
            elif case == "read":
                original = record
                (review / "air72-ssd-auto-receipt.log").write_bytes(record)
                if (f"air72-check: release={release} result=PASS".encode() not in record or
                        b"air72-ssd: stopped" not in record or b"air72-check: readonly=yes" not in record or
                        record.count(b"air72-check: path=") != 2 or
                        "air72-check: report saved, USB unmounted" not in text):
                    raise RuntimeError(f"Missing SSD evidence, see {serial}")
            elif record != original or "SSD untouched" not in text or "ahci: abar=" in text:
                raise RuntimeError(f"Unexpected SSD admission or report change, see {serial}")
            print(f"PASS unattended {case}, unchanged SSD, clean USB, automatic reset", flush=True)


if __name__ == "__main__":
    main()
