#!/usr/bin/env python3
"""Build a live CD or USB disk, boot it, and rebuild its successor."""
import argparse
from functools import partial
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zlib

import selfhost_usb
from native_cc_smoke import ROOT, run_guest
from native_kernel_smoke import MARKER
from exfat_test_image import ExfatFixture

BASE = ROOT/"build/review/selfhost"
SDK = ROOT/"build/selfhost/sdk"
UEFI_LOADER = b"Limine 11.4.1-srvr UEFI source build"
SOURCE_LOADER = b"Limine 11.4.1-srvr BIOS source build"
OLD = ROOT/"build/review/native-system"


def rng_devices():
    # The onboard build runs curl --version, which initializes TLS even
    # in the diskless guest without a network interface.
    return ["-object", "rng-random,id=rng0,filename=/dev/urandom",
            "-device", "virtio-rng-pci,rng=rng0,disable-legacy=on"]


def ovmf_args():
    code = Path(os.environ.get("OVMF_CODE", "/usr/share/OVMF/OVMF_CODE_4M.fd"))
    nvram = Path(os.environ.get("OVMF_VARS", "/usr/share/OVMF/OVMF_VARS_4M.fd"))
    if not code.is_file() or not nvram.is_file():
        raise RuntimeError("Set OVMF_CODE and OVMF_VARS to a matching firmware pair")
    return ("-drive", f"if=pflash,format=raw,readonly=on,file={code}",
            "-drive", f"if=pflash,format=raw,snapshot=on,file={nvram}")


def transition_menu(qmp, wait):
    """One-time Limine menu edit. The previous guest CD remains unmodified."""
    wait(b"Booting automatically", 30)
    qmp.key("e")

    def key(code):
        # Wait for each repaint so keys cannot outrun the serial BIOS.
        wait(b"\x1b[23;1H\\-------", 10)
        qmp.key(code)

    for code in ["down", "down", "end"] + ["backspace"]*len("srvros.storage=ram srvros.ram-writable=on"):
        key(code)
    for char in "srvros.virtio=on":
        key({".":"dot","=":"equal"}.get(char, char))
    key("f10")


def command(serial, wait, line, success, timeout=60):
    serial.sendall(line.encode()+b"\n")
    wait(success, timeout)
    wait(b"srv> ", timeout)


def rebuild(wait, serial, output, manifests=None, usb=False, guest_manifests=False):
    if MARKER not in output or b"init: guest-built system" not in output:
        raise RuntimeError("wrong seed OS")
    script = "run /fat/bin/sh /build/sdk/rebuild.sh" + (" usb" if usb else "")
    command(serial, wait, script, b"run: pid=", 5400)
    for marker in (b"SELFHOST_TOOLCHAIN", b"Limine linked ", b"SELFHOST_LIMINE",
                   b"SELFHOST_KERNEL", b"USB complete" if usb else b"ISO complete", b"SELFHOST_COMPLETE"):
        if marker not in output:
            raise RuntimeError(f"did not reach {marker!r}")
    if manifests is None and b"SELFHOST_REBOOTSTRAP" not in output:
        raise RuntimeError("missing second compiler pass")
    if manifests is None or b"SELFHOST_ARCHIVES" in output:
        for marker in (b"SELFHOST_ARCHIVES", b"GMAKE_PROBE_OK", b"GMAKE_SMOKE_OK", b"SELFHOST_ELF"):
            if marker not in output:
                raise RuntimeError(f"missing developer tool step {marker!r}")
    if usb or UEFI_LOADER in output:
        media = b"USB GPT FAT32 EFI/BOOT/BOOTX64.EFI" if usb else b"EFI/BOOT/BOOTX64.EFI "
        for marker in (b"PE BOOTX64.EFI (", b"SELFHOST_UEFI", media):
            if marker not in output:
                raise RuntimeError(f"missing UEFI build step {marker!r}")
    # Git builds generate the manifests inside SrvrOS. Validate their
    # serial compilation records against the exported image after shutdown.
    if not guest_manifests:
        verify_compilation(output, manifests)
    command(serial, wait, "fsck /build", b"leaks=0 fat=0 errors=0 ok", 120)
    command(serial, wait, "fsck /fat", b"leaks=0 fat=0 errors=0 ok", 120)


def verify_compilation(output, manifests, gcc=False):
    kernel = b"KERNELCC " if gcc else b"CC "
    for label, name in ((kernel, "kernel/sources"), (b"USERCC ", "system/commands")):
        actual = [line[len(label):] for line in output.splitlines() if line.startswith(label)]
        expected = manifests[name] if manifests else (SDK/name).read_bytes()
        if actual != expected.splitlines():
            raise RuntimeError(f"incomplete compilation of {name}")


def transition(qmp, wait, serial, evidence, output, usb=False):
    if b"exfat: mounted /fat from virtio0" not in output:
        raise RuntimeError("live filesystem not mounted")
    command(serial, wait, "mount exfat virtio1 /build", b"type=exfat mode=rw")
    rebuild(wait, serial, output, usb=usb)
    command(serial, wait, "sync", b"sync: complete")


def work_disk(path, sources=False):
    args = [sys.executable, ROOT/"tools/mk_exfat_image.py", path, "--work-disk"]
    if sources:
        args.append("--sdk="+str(SDK))
    subprocess.run(args, check=True)


def first(qemu, flags=(), usb=False):
    logs = BASE/"transition"
    logs.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        live, work = tmp/"live.exfat", tmp/"work.exfat"
        # Take the live system bytes directly from the unmodified previous CD.
        archive = tmp/"initramfs.tar"
        subprocess.run(["xorriso", "-osirrox", "on", "-indev", OLD/"srvros.iso",
                        "-extract", "/boot/initramfs.tar", archive], check=True)
        archive.chmod(0o600)  # Early live CDs have no Rock Ridge mode fields.
        with tarfile.open(archive) as tf:
            live.write_bytes(tf.extractfile("./srvros.exfat").read())
        archive.unlink()
        work_disk(work, True)
        devices = ["-drive",f"if=none,id=work,file={work},format=raw",
                   "-device","virtio-blk-pci,drive=work,disable-legacy=on"]
        try:
            run_guest(qemu, live, logs, tmp, OLD/"srvros.iso", partial(transition, usb=usb), "1536M",
                      virtio=True, extra_devices=[*flags, *devices], boot_menu=transition_menu)
        finally:
            shutil.move(str(work),logs/work.name)
    disk = ExfatFixture((logs/"work.exfat").read_bytes())
    suffix = "img" if usb else "iso"
    (BASE/f"first.{suffix}").write_bytes(disk.read(f"sdk/system/srvros.{suffix}"))
    print("Transition built first self-hosting image", flush=True)


def check_usb(output, blocks=425984):
    if f"usb-storage: usb0 blocks={blocks} sector=512 mode=read-only".encode() not in output:
        raise RuntimeError("missing read-only USB boot drive")


def onboard(qmp, wait, serial, evidence, output, banner=SOURCE_LOADER, usb=False):
    if banner not in output:
        raise RuntimeError("missing guest-built Limine banner")
    if b"selfhost: volatile build workspace ready at /build" not in output:
        raise RuntimeError("missing onboard build volume")
    if b"exfat: mounted /fat from live-ram" not in output:
        raise RuntimeError("unexpected system disk")
    if usb:
        check_usb(output)
    rebuild(wait, serial, output, usb=usb)
    start = len(output)
    command(serial, wait, "run /fat/bin/sh /build/sdk/check.sh", b"run: pid=", 300)
    report = output[start:]
    if report.count(b"SDK_LINK_OK") != 2 or b"SDK_TOOLS_OK" not in report:
        raise RuntimeError("installed SDK test failed")
    command(serial, wait, "fsck /build", b"leaks=0 fat=0 errors=0 ok", 120)
    # No export media are mounted until the complete image exists in RAM.
    command(serial, wait, "mount exfat virtio0 /out", b"type=exfat mode=rw")
    action = "export-usb" if usb else "export"
    command(serial, wait, "run /build/sdk/system/mkiso "+action,
            b"USB exported " if usb else b"ISO exported ", 1800)
    command(serial, wait, "fsck /out", b"leaks=0 fat=0 errors=0 ok", 120)
    command(serial, wait, "sync", b"sync: complete")


def second(qemu, flags=(), uefi=False, usb=False):
    uefi = uefi or usb
    suffix = "img" if usb else "iso"
    parent = BASE/f"first.{suffix}"
    name = f"srvros.{suffix}"
    logs = BASE/"rebuild"
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        spare = tmp/"export.exfat"
        work_disk(spare)
        devices = ["-drive", f"if=none,id=out,file={spare},format=raw",
                   "-device", "virtio-blk-pci,drive=out,disable-legacy=on"]
        check_boot = partial(onboard, banner=UEFI_LOADER if uefi else SOURCE_LOADER, usb=usb)

        if uefi:
            flags = (*flags, *ovmf_args())
        run_guest(qemu, None, logs, tmp, parent, check_boot, "1536M", usb_boot=usb,
                  extra_devices=[*flags, *devices, "-nic", "none"])
        result = ExfatFixture(spare.read_bytes()).read(name)
        (BASE/name).write_bytes(result)
    if result != parent.read_bytes():
        raise RuntimeError("the next image differs from its parent")
    print("Identical successor SHA-256", hashlib.sha256(result).hexdigest(), flush=True)


def verify_efi_link(disk):
    executable = disk.read("sdk/system/BOOTX64.EFI")
    if UEFI_LOADER not in executable or executable[:2] != b"MZ":
        raise RuntimeError("wrong EFI loader")
    pe, = struct.unpack_from("<I", executable, 0x3c)
    if (executable[pe:pe+6] != b"PE\0\0\x64\x86" or
            struct.unpack_from("<H", executable, pe+24)[0] != 0x20b or
            struct.unpack_from("<H", executable, pe+24+68)[0] != 10):
        raise RuntimeError("expected x86-64 PE32+ EFI application")
    for name in disk.read("sdk/uefi/objects").decode().splitlines():
        if not disk.read("sdk/uefi/"+name).startswith(b"\x7fELF\x02"):
            raise RuntimeError("missing EFI object "+name)


def verify_efi(boot, disk):
    # Check the actual boot catalog and image, independently of OVMF's
    # ability to discover an alternative device or fallback boot path.
    esp = (boot/"efi.img").read_bytes()
    with (BASE/"first.iso").open("rb") as iso:
        iso.seek(17*2048 + 71)
        catalog, = struct.unpack("<I", iso.read(4))
        iso.seek(catalog*2048 + 64)
        entry = iso.read(64)
        if entry[:4] != bytes([0x91, 0xef, 1, 0]) or entry[32:34] != bytes([0x88, 0]):
            raise RuntimeError("missing EFI El Torito section")
        sectors, lba = struct.unpack_from("<HI", entry, 38)
        iso.seek(lba*2048)
        if len(esp) != sectors*512 or iso.read(len(esp)) != esp:
            raise RuntimeError("incorrect EFI catalog extent")
    executable = disk.read("sdk/system/BOOTX64.EFI")
    if shutil.which("mtype"):
        installed = subprocess.check_output(["mtype", "-i", boot/"efi.img", "::/EFI/BOOT/BOOTX64.EFI"])
        if installed != executable:
            raise RuntimeError("EFI program differs from guest link")
    elif esp.count(executable) != 1:
        raise RuntimeError("missing guest EFI program in FAT image")
    print("Verified El Torito EFI entry, FAT image and guest-linked BOOTX64.EFI", flush=True)


def verify_limine(boot, disk):
    # mkiso fills the El Torito boot information table after assembly.
    # Every other byte must come straight from the guest NASM invocation.
    linked = disk.read("sdk/system/limine-bios.sys")
    cd = disk.read("sdk/system/limine-bios-cd.bin")
    prefix = disk.read("sdk/bios/stage2.bin")
    if not prefix or not linked.startswith(prefix) or SOURCE_LOADER not in linked:
        raise RuntimeError("bad linked Limine stages")
    decompressor = disk.read("sdk/bios/decompressor.bin")
    packed = disk.read("sdk/bios/stage2.bin.limlz")
    offset = 2048 + ((len(decompressor) + 15) & ~15)
    if (not decompressor or not cd.startswith(decompressor, 2048) or
            not cd.startswith(packed, offset) or
            packed[:4] != struct.pack("<I", zlib.crc32(prefix))):
        raise RuntimeError("CD decompressor or compressed stage 2 mismatch")
    expected = bytearray(cd)
    checksum = sum(x for x, in struct.iter_unpack("<I", cd[64:])) & 0xffffffff
    struct.pack_into("<IIII", expected, 8, 16, 25, len(cd), checksum)
    if ((boot/"limine/limine-bios.sys").read_bytes() != linked or
            (boot/"limine/limine-bios-cd.bin").read_bytes() != expected):
        raise RuntimeError("CD boot files differ from guest products")
    for name in disk.read("sdk/bios/objects").decode().splitlines():
        if not disk.read("sdk/bios/"+name).startswith(b"\x7fELF\x01"):
            raise RuntimeError("missing BIOS object "+name)
    print("Verified both guest-built BIOS files", flush=True)


def verify_first(usb=False):
    # Inspect the guest output directly with independent readers.
    with tempfile.TemporaryDirectory() as tmp:
        boot = Path(tmp)/"boot"
        if usb:
            selfhost_usb.extract(BASE/"first.img", boot)
        else:
            subprocess.run(["xorriso", "-osirrox", "on", "-indev", BASE/"first.iso",
                            "-extract", "/boot", boot], check=True)
        disk = ExfatFixture((BASE/"transition/work.exfat").read_bytes())
        if (boot/"srvros.elf").read_bytes() != disk.read("sdk/kernel/srvros.elf"):
            raise RuntimeError("boot kernel differs from linked kernel")
        with tarfile.open(boot/"initramfs.tar") as tf:
            for name in ("init", "sh"):
                if tf.extractfile("./"+name).read() != disk.read("sdk/system/bin/"+name):
                    raise RuntimeError("wrong "+name)
            system = ExfatFixture(tf.extractfile("./srvros.exfat").read())
            tree = ExfatFixture(tf.extractfile("./build.exfat.prefix").read())
        verify_efi_link(disk)
        if usb:
            selfhost_usb.verify(boot, disk)
        else:
            verify_limine(boot, disk)
            verify_efi(boot, disk)
    for folder in ("ar", "bios", "elftools", "gmake", "i386", "lib", "nasm", "system", "uefi"):
        for name, _ in tree.entries(tree.read("sdk/"+folder)):
            if name.lower().endswith((".bin", ".sys", ".o", ".a", ".limlz", ".efi", ".img")) or name in (
                    "ar", "ranlib", "gmake", "objdump", "elftools", "cc32", "nasm", "ld32", "limlzpack", "pe64"):
                raise RuntimeError("carried boot build product " + name)
    for line in disk.read("sdk/system/files").decode().splitlines():
        src, dst = line.split()
        path = "sdk/"+src[3:] if src.startswith("../") else "sdk/system/"+src
        if disk.read(path) != system.read(dst):
            raise RuntimeError("wrong installed file "+dst)
    pairs = disk.read("sdk/system/inputs").decode().splitlines()
    for pair in pairs:
        src, dst = pair.split()
        if tree.read(dst) != disk.read(dst) or tree.read(dst) != (SDK/src[3:]).read_bytes():
            raise RuntimeError("wrong source "+dst)
    for path in ("sdk/kernel/obj", "sdk/system/obj", "sdk/system/bin"):
        if list(tree.entries(tree.read(path))):
            raise RuntimeError("shipped old products in "+path)
    print("Verified live files and",len(pairs),"onboard inputs",flush=True)


def usb_session(output, image):
    if (UEFI_LOADER not in output or b"exfat: mounted /fat from live-ram" not in output or
            b"selfhost: volatile build workspace ready at /build" not in output):
        raise RuntimeError("missing USB live system")
    check_usb(output, image.stat().st_size//512)


def write_stick(qemu, flags, parent, reference, target, blocks):
    """The only disks are the read-only source stick and a blank USB target."""
    logs = BASE/target.stem
    logs.mkdir(parents=True, exist_ok=True)
    if not 425984 <= blocks <= 0xffffffff:
        raise ValueError("expected a disk of 425984 to 4294967295 sectors")
    with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory(dir=BASE) as out:
        tmp = Path(tmp)
        blank = Path(out)/"blank.raw"
        with blank.open("xb") as disk:
            disk.truncate(blocks*512)
        selfhost_usb.extract(parent, tmp/"boot")
        with tarfile.open(tmp/"boot/initramfs.tar") as tf:
            tree = ExfatFixture(tf.extractfile("./build.exfat.prefix").read())
        manifests = {name:tree.read("sdk/"+name) for name in ("kernel/sources", "system/commands")}
        del tree

        def install(qmp, wait, serial, evidence, output):
            usb_session(output, parent)
            if f"usb-storage: usb1 blocks={blocks} sector=512".encode() not in output:
                raise RuntimeError("missing second USB drive")
            command(serial, wait, "block", f"block: usb1 blocks={blocks} ".encode())
            line = f"usbwrite usb1 {blocks} ERASE"
            command(serial, wait, f"usbwrite usb1 {blocks}", b"usage: usbwrite")
            command(serial, wait, f"usbwrite usb1 {blocks-1} ERASE", b"usbwrite: incorrect geometry")
            command(serial, wait, f"usbwrite usb0 {parent.stat().st_size//512} ERASE",
                    b"usbwrite: refusing partitioned disk")
            command(serial, wait, line, b"usbwrite: build /build/sdk/system/srvros.img first")
            rebuild(wait, serial, output, manifests, usb=True)
            serial.sendall(line.encode()+b"\n")
            wait(b"ERASE\r\n", 30)
            wait(b"srv> ", 3600)
            if f"usbwrite: verified usb1 sectors={blocks} image_bytes=218103808".encode() not in output:
                raise RuntimeError("guest did not verify the written USB disk")
            command(serial, wait, line, b"usbwrite: nonblank target", 120)
            command(serial, wait, "fsck /build", b"leaks=0 fat=0 errors=0 ok", 120)

        run_guest(qemu, None, logs, tmp, parent, install, "1536M", usb_boot=True, usb_target=blank,
                  extra_devices=[*flags, *ovmf_args(), "-nic", "none"])
        selfhost_usb.verify_written(reference, blank)
        blank.replace(target)
    print("Verified guest-written", target.name, blocks, "sectors", flush=True)
    if blocks <= 2048*1024:
        with target.open("rb") as disk:
            print("SHA-256", hashlib.file_digest(disk, "sha256").hexdigest(), flush=True)


def usb_chain(qemu, flags, source):
    large = BASE/"larger.img"
    exact = BASE/"srvros.img"
    if source.resolve() in (large.resolve(), exact.resolve()):
        raise ValueError("keep the seed outside the two output paths")
    write_stick(qemu, flags, source, source, large, 256*2048)
    write_stick(qemu, flags, large, source, exact, 208*2048)
    if source.read_bytes() != exact.read_bytes():
        raise RuntimeError("equal-size media differ")
    check_written_boot(qemu, flags, exact)


def check_written_boot(qemu, flags, exact):
    from native_system_smoke import boot
    logs = BASE/"boot"
    logs.mkdir(parents=True, exist_ok=True)

    def last(qmp, wait, serial, evidence, output):
        usb_session(output, exact)
        command(serial, wait, "fsck /build", b"leaks=0 fat=0 errors=0 ok", 120)
        boot(qmp, wait, serial, evidence, output)

    with tempfile.TemporaryDirectory() as tmp:
        run_guest(qemu, None, logs, Path(tmp), exact, last, "1536M", usb_boot=True,
                  extra_devices=[*flags, *ovmf_args(), "-nic", "none"])
    print("Booted", exact.name, "alone and passed desktop checks", flush=True)


def final_boot(qemu, image, flags=(), uefi=False, usb=False):
    uefi = uefi or usb
    from native_system_smoke import boot
    if uefi:
        flags = (*flags, *ovmf_args())
    logs = BASE/"boot"
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        # Only the boot medium is attached. The host reads manifests
        # independently to check the commands seen on the serial port.
        if usb:
            selfhost_usb.extract(image, Path(tmp)/"boot")
            archive = Path(tmp)/"boot/initramfs.tar"
        else:
            archive = Path(tmp)/"initramfs.tar"
            subprocess.run(["xorriso", "-osirrox", "on", "-indev", image,
                            "-extract", "/boot/initramfs.tar", archive], check=True)
        with tarfile.open(archive) as tf:
            tree = ExfatFixture(tf.extractfile("./build.exfat.prefix").read())
        manifests = {name:tree.read("sdk/"+name) for name in ("kernel/sources", "system/commands")}
        del tree
        checksum = subprocess.check_output(["cksum", image]).split()[:2]

        def diskless(qmp, wait, serial, evidence, output):
            if (UEFI_LOADER if uefi else SOURCE_LOADER) not in output:
                raise RuntimeError("missing guest-built Limine banner")
            if b"selfhost: volatile build workspace ready at /build" not in output:
                raise RuntimeError("no onboard workspace")
            if usb:
                check_usb(output)
            rebuild(wait, serial, output, manifests, usb=usb)
            path = "/build/sdk/system/" + ("srvros.img" if usb else "srvros.iso")
            command(serial, wait, "run /fat/bin/cksum "+path,
                    b" ".join(checksum)+b" "+path.encode(), 600)
            boot(qmp, wait, serial, evidence, output)

        run_guest(qemu, None, logs, Path(tmp), image, diskless, "1536M", usb_boot=usb,
                  extra_devices=[*flags, "-nic", "none"])
    print("Offline single-medium rebuild and desktop checks passed", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--diskless", "--offline", type=Path, help="only test this self-hosting image")
    parser.add_argument("--kvm", action="store_true", help="use KVM acceleration on Linux")
    parser.add_argument("--uefi", action="store_true", help="boot successors with OVMF")
    parser.add_argument("--usb", action="store_true", help="build and boot raw UEFI USB media")
    parser.add_argument("--write-usb", action="store_true", help="write and boot two successive USB disks")
    parser.add_argument("--usb-sectors", type=int,
                        help="rehearse a particular 512-byte sector count on a sparse VM disk")
    args = parser.parse_args()
    if args.usb_sectors is not None:
        if not args.diskless or args.write_usb or not 425984 <= args.usb_sectors <= 0xffffffff:
            parser.error("--usb-sectors requires --offline SEED and 425984..4294967295 sectors")
        if not args.diskless.is_file() or args.diskless.stat().st_size != 218103808:
            parser.error("use the original 208 MiB seed file")
        args.usb = True
    if args.write_usb:
        args.usb = True
    if args.usb and not shutil.which("mcopy"):
        parser.error("USB verification requires mtools (mcopy)")
    if args.uefi or args.usb:
        ovmf_args()
        BASE = ROOT/("build/review/selfhost-usb" if args.usb else "build/review/selfhost-uefi")
    flags = (*(["-accel", "kvm"] if args.kvm else []), *rng_devices())
    if args.usb_sectors is not None:
        BASE = ROOT/"build/review/selfhost-usb-size"/str(args.usb_sectors)
        target = BASE/"candidate.img"
        if target.resolve() == args.diskless.resolve():
            parser.error("select a separate source image")
        write_stick(args.qemu, flags, args.diskless, args.diskless, target, args.usb_sectors)
        check_written_boot(args.qemu, flags, target)
    elif args.write_usb:
        BASE = ROOT/"build/review/selfhost-usb-write"
        if not args.diskless:
            first(args.qemu, flags, True)
            verify_first(True)
        usb_chain(args.qemu, flags, args.diskless or BASE/"first.img")
    elif args.diskless:
        final_boot(args.qemu, args.diskless, flags, args.uefi, args.usb)
    else:
        first(args.qemu, flags, args.usb)
        verify_first(args.usb)
        second(args.qemu, flags, args.uefi, args.usb)
        image = BASE/("srvros.img" if args.usb else "srvros.iso")
        final_boot(args.qemu, image, flags, args.uefi, args.usb)
