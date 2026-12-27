#!/usr/bin/env python3
"""Assemble a disposable UEFI developer disk from two trusted SrvrOS image files."""
import argparse
import mmap
from pathlib import Path
import secrets
import shutil
import struct
import subprocess
import tempfile
import zlib

from exfat_test_image import ExfatFixture, check_clean_image
from selfhost_usb import esp_extent

MIB = 1024 * 1024
SEED = 208 * MIB
CONTROL = 619 * MIB
WORK = 620 * MIB
STATE_TYPE = "634b879d-f4d8-4ccb-b6c1-a21b07996726"
PROFILE = b"""export PATH=/fat/bin:/out/local/bin:/
export M4=/out/local/bin/m4
export CMAKE_ROOT=/out/local/share/cmake-2.8
srvr() { /fat/bin/sh /out/srvros-work/srvr.sh $@; }
"""


def personalize(path, serial):
    check_clean_image(path)
    with path.open("r+b") as f, mmap.mmap(f.fileno(), 0) as data:
        disk = ExfatFixture(data[:512])
        disk.data = data
        if (disk.sector != 512 or disk.count > 8 * disk.cluster or
                struct.unpack_from("<Q", data, 72)[0] * 512 != len(data) or
                data[:12*512] != data[12*512:24*512]):
            raise ValueError("expected a generated SrvrOS exFAT disk with mirrored boot sectors")
        root = disk.chain(disk.root)
        names = {name.lower() for name, _ in disk.entries(root)}
        if "srvros-work" in names or not {"local", "os", "ports"} <= names:
            raise ValueError("expected an unpersonalized native development workspace")
        try:
            metadata = disk.read(".srvros/meta")
        except StopIteration as exc:
            raise ValueError("missing saved developer metadata") from exc
        if not metadata.startswith(b"SRVROSMETA1\n") or b"\n/out\t" not in metadata:
            raise ValueError("expected saved identities under /out")
        if not any(root[i] == 0 for i in range(0, disk.cluster, 32)):
            raise ValueError("first root cluster is full")
        profile = PROFILE
        if "sdk" in names:
            try:
                gcc = disk.read("sdk/stage2/gcc")
            except StopIteration:
                gcc = b""
            if gcc.startswith(b"\x7fELF"):
                profile += (b"export PATH=/out/sdk/stage2:/out/sdk/sdk/bin:/fat/bin:/out/local/bin:/\n"
                            b"export CC=/out/sdk/stage2/gcc\nexport CXX=/out/sdk/stage2/g++\n")
        disk.add_directory_files("srvros-work", {
            ".workspace": f"SRVROS-WORKSPACE-V1 {serial:08x}\n".encode(),
            ".profile": profile,
            **{name: (Path(__file__).parent/"developer"/name).read_bytes()
               for name in ("srvr.sh", "kernel.sh", "package.sh", "incremental.c", "loader.sh", "selector.c")},
        })
        struct.pack_into("<Q", data, 64, WORK//512)
        struct.pack_into("<I", data, 100, serial)
        checksum = 0
        for i, byte in enumerate(data[:11*512]):
            if i not in (106, 107, 112):
                checksum = (((checksum & 1) << 31) + (checksum >> 1) + byte) & 0xffffffff
        data[11*512:12*512] = struct.pack("<I", checksum)*128
        data[12*512:24*512] = data[:12*512]
    print(check_clean_image(path), end="", flush=True)


def initial_record(serial):
    data = struct.pack("<5I", 0x31525653, serial, 1, 0, 0).ljust(508, b"\0")
    return data + struct.pack("<I", zlib.crc32(data))


def layout(stick, size):
    partitions = [
        (MIB, 207*MIB, "ef00", "SrvrOS recovery"),
        (207*MIB, 413*MIB, "0700", "SrvrOS A"),
        (413*MIB, CONTROL, "0700", "SrvrOS B"),
        (CONTROL, WORK, STATE_TYPE, "SrvrOS boot state"),
        (WORK, WORK+size, "0700", "SrvrOS workspace"),
    ]
    options = []
    for i, (start, end, kind, name) in enumerate(partitions, 1):
        options.extend([f"-n{i}:{start//512}:{end//512-1}", f"-t{i}:{kind}", f"-c{i}:{name}"])
    with stick.open("xb") as fp:
        fp.truncate(WORK+size+MIB)
    subprocess.run(["sgdisk", "-o", *options, stick], check=True)


def build_selector(image, logs, kvm):
    """Use the seed's own compiler, NASM sources, Limine and PE linker."""
    from git_https_smoke import shell
    from install_devkit_https import read_disk
    from selfhost_smoke import command, ovmf_args, rng_devices, run_guest

    logs.mkdir()
    exchange = logs/"loader.exfat"
    with exchange.open("xb") as fp:
        fp.truncate(64*MIB)
    subprocess.run(["mkfs.exfat", "-c", "16K", exchange], check=True)
    fs = ExfatFixture(exchange.read_bytes())
    fs.add_directory_files("srvros-work", {
        name: (Path(__file__).parent/"developer"/name).read_bytes()
        for name in ("selector.c", "loader.sh")})
    exchange.write_bytes(fs.data)

    def compile_loader(qmp, wait, serial, evidence, output):
        command(serial, wait, "mount exfat virtio0 /out", b"type=exfat mode=rw")
        run = shell(wait, serial, output)
        run("/fat/bin/sh /out/srvros-work/loader.sh", timeout=1200)
        run("cp /build/selector.efi /out/selector.efi")
        serial.sendall(b"exit\n")
        wait(b"srv> ", 60)
        command(serial, wait, "fsck /out", b"leaks=0 fat=0 errors=0 ok", 180)
        command(serial, wait, "unmount /out", b"unmounted")

    with tempfile.TemporaryDirectory() as tmp:
        run_guest("qemu-system-x86_64", None, logs, Path(tmp), image, compile_loader,
                  "3072M", usb_boot=True, extra_devices=[
                      *(["-accel", "kvm"] if kvm else []), *ovmf_args(), *rng_devices(), "-nic", "none",
                      "-drive", f"if=none,id=loader,file={str(exchange).replace(',', ',,')},format=raw",
                      "-device", "virtio-blk-pci,drive=loader,disable-legacy=on"])
    check_clean_image(exchange)
    with read_disk(exchange) as volume:
        (logs/"selector.efi").write_bytes(volume.read("selector.efi"))
    return logs/"selector.efi"


def assemble(image, workspace, selector, output, kvm=False):
    for src in (image, workspace, *([selector] if selector else [])):
        if not src.is_file():
            raise ValueError(f"need a regular file: {src}")
    if output.exists() or output.is_symlink():
        raise FileExistsError(output)
    if image.stat().st_size != SEED or esp_extent(image) != MIB:
        raise ValueError("expected a 208 MiB self-host USB image")
    size = workspace.stat().st_size
    if not size or size % MIB:
        raise ValueError("expected a MiB-aligned workspace")
    kernel = subprocess.check_output(["mcopy", "-i", f"{image}@@{MIB}", "::/boot/srvros.elf", "-"])
    if b"srvros.developer-volume=" not in kernel or b"developer: trial ready" not in kernel:
        raise ValueError("the seed kernel must support developer volumes and installation")
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        tmp = Path(directory)
        work, stick = tmp/"work.exfat", tmp/"developer.img"
        serial = secrets.randbelow(0xffffffff) + 1
        shutil.copyfile(workspace, work)
        personalize(work, serial)
        if selector is None:
            selector = build_selector(image, tmp/"loader", kvm)
        loader = selector.read_bytes()
        if not loader.startswith(b"MZ") or b"developer: consumed trial" not in loader:
            raise ValueError("expected a developer Limine selector")
        layout(stick, size)
        with stick.open("r+b") as fp, image.open("rb") as boot, work.open("rb") as src:
            boot.seek(MIB)
            fp.seek(MIB)
            for _ in range(206):
                chunk = boot.read(MIB)
                if len(chunk) != MIB:
                    raise ValueError("short ESP read")
                fp.write(chunk)
            fp.seek(CONTROL)
            fp.write(initial_record(serial)*2)
            fp.seek(WORK)
            shutil.copyfileobj(src, fp, MIB)
        volume = f"{stick}@@{MIB}"
        config = subprocess.check_output(["mtype", "-i", volume, "::/boot/limine/limine.conf"])
        if (config.count(b"cmdline: ") != 1 or b"srvros.developer-volume" in config or
                b"srvros.workspace-volume" in config or b"srvros.slot=" in config or
                b"srvros.usb-storage=rw" in config):
            raise ValueError("unexpected Limine configuration")
        subprocess.run(["mcopy", "-o", "-i", volume, selector, "::/EFI/BOOT/BOOTX64.EFI"], check=True)
        # mtools updates the primary free-cluster hint only. Keep the second
        # FSInfo sector in sync with the self-host USB format.
        with stick.open("r+b") as fp:
            fp.seek(MIB+512)
            info = fp.read(512)
            fp.seek(MIB+7*512)
            fp.write(info)
        subprocess.run(["sgdisk", "-v", stick], check=True)
        stick.chmod(0o600)
        output.hardlink_to(stick)
        print(f"Workspace {serial:08x} on {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selector", type=Path, help="reuse the matching guest-built selector.efi")
    parser.add_argument("--kvm", action="store_true")
    for name in ("image", "workspace", "output"):
        parser.add_argument("--"+name, type=Path, required=True)
    assemble(**vars(parser.parse_args()))
