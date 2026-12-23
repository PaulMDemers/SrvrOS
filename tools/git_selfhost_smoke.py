"""Clone the published SrvrOS tree in the guest and build and boot a USB image."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tarfile
import tempfile

from devkit.https import sources
from devkit.stage import ROOT, SDK, command as generate
from devkit_smoke import check_run
from exfat_test_image import ExfatFixture, check_clean_image
from git_https_smoke import devices
from install_devkit_https import read_disk
from native_system_smoke import boot
from selfhost import checkout
from selfhost_smoke import (command, run_guest, ovmf_args, rebuild,
                            usb_session)
import selfhost_usb

ARCHIVES = ("upstream/gcc/gcc-core-4.2.4.tar.bz2",
            "upstream/gdb/gdb-7.6.2.tar.bz2",
            "upstream/python3/Python-3.10.19.tar.xz")


def checkout_sources(sdk):
    checkout.generate(SDK, sdk/"checkout.edits")
    shutil.copyfile(ROOT/"tools/selfhost/checkout.c", sdk/"checkout.c")
    lines = ["set -e", "source /devkit/sdk/env.sh", "cd /devkit", "dhcp",
             "git --version", "cc -Isdk/git/zlib -o apply-sdk sdk/checkout.c sdk/git/libz.a"]
    for module, oid in checkout.pins().items():
        if not module:
            location = "/devkit/os"
            lines.append(f"git clone --revision={oid} https://github.com/PaulMDemers/SrvrOS.git os")
        else:
            nested = module.startswith("ports/")
            lines.append("cd /out/ports" if nested else "cd /devkit/os")
            option = "--directory=/out/ports " if module == "ports" else ""
            lines.append("git submodule update --init " + option + module.removeprefix("ports/"))
            location = ("/out/" if nested or module == "ports" else "/devkit/os/") + module
        lines.extend(["cd "+location, "git rev-parse HEAD", "echo Checked-out "+(module or "SrvrOS")])
        if module == "ports":
            lines.extend("git hash-object " + name for name in ARCHIVES)
    lines.append("/devkit/apply-sdk /devkit/sdk/checkout.edits")
    # Update the bootstrap recipe before the seed compiler builds libc.
    for rel in ("bootstrap/Makefile", "kernel/sources", "system/commands", "system/inputs",
                "system/files", "system/ca-refresh.svc"):
        name = "checkout." + Path(rel).name
        shutil.copyfile(SDK/rel, sdk/name)
        lines.append(f"cp /devkit/sdk/{name} /build/sdk/{rel}")
    (sdk/"checkout.sh").write_text("\n".join(lines)+"\n")


def verify_checkouts(disk, out):
    """Compare every checked-out file with its committed Git blob after shutdown."""
    count = 0
    with read_disk(disk) as work, read_disk(out) as ports:
        for module, commit in checkout.pins().items():
            if module == "ports" or module.startswith("ports/"):
                fs, root = ports, module
            else:
                fs, root = work, "os/" + module if module else "os"
            for record in checkout.git(module, "ls-tree", "-rz", commit).split(b"\0"):
                if not record:
                    continue
                metadata, name = record.split(b"\t", 1)
                mode, kind, oid = metadata.split()
                if mode == b"160000":
                    continue
                path = root + "/" + name.decode()
                try:
                    data = fs.read(path)
                except StopIteration:
                    raise RuntimeError("missing checkout file " + path) from None
                digest = hashlib.sha1(f"blob {len(data)}\0".encode())
                digest.update(data)
                if kind != b"blob" or digest.hexdigest().encode() != oid:
                    raise RuntimeError("checkout content mismatch " + path)
                count += 1
    print("Verified", count, "checked-out blobs", flush=True)


def run(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    disk, out = base/"work.exfat", base/"ports.exfat"
    if args.installed:
        shutil.copyfile(args.installed, disk)
    else:
        sources(disk, args.ca, checkout=checkout_sources)
    generate(ROOT/"tools/mk_exfat_image.py", out, "--work-disk-1g")
    extra = devices(disk, args.kvm)
    extra += ["-drive", f"if=none,id=ports,file={out},format=raw",
              "-device", "virtio-blk-pci,drive=ports,disable-legacy=on"]
    image = base/"srvros.img"

    def build(qmp, wait, serial, evidence, output):
        usb_session(output, args.image)
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 120)
        command(serial, wait, "mount exfat virtio1 /out", b"type=exfat mode=rw", 120)
        if not args.installed:
            if not check_run(serial, wait, output, "build.sh", [b"GIT_HTTPS_READY"]):
                raise RuntimeError("native Git build failed")
            print("Built Git, TLS and curl", flush=True)
        commits = checkout.pins()
        expected = [oid.encode() for oid in commits.values()]
        expected.extend(checkout.git("ports", "rev-parse", commits["ports"]+":"+name).strip()
                        for name in ARCHIVES)
        if not check_run(serial, wait, output, "checkout.sh", expected) or b"CHECKOUT_READY " not in output:
            raise RuntimeError("guest checkout or source preparation failed")
        print("Verified GitHub clone and pinned submodules", flush=True)
        rebuild(wait, serial, output, usb=True)
        command(serial, wait, "run /build/sdk/system/mkiso export-usb", b"USB exported ", 1800)
        for volume in ("/devkit", "/out"):
            command(serial, wait, "fsck "+volume, b"leaks=0 fat=0 errors=0 ok", 600)
        command(serial, wait, "sync", b"sync: complete", 600)

    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, base, Path(tmp), args.image.resolve(), build,
                  "3072M", usb_boot=True, extra_devices=extra)
    for volume in disk, out:
        print(check_clean_image(volume), flush=True)
    verify_checkouts(disk, out)
    with read_disk(out) as fs:
        image.write_bytes(fs.read("srvros.img"))
    verify_refresh_image(image)
    print("Guest USB image", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
    boot_image(args, image, base/"boot")


def verify_refresh_image(image):
    with tempfile.TemporaryDirectory() as tmp:
        files = Path(tmp)/"usb"
        selfhost_usb.extract(image, files)
        with tarfile.open(files/"initramfs.tar") as archive:
            trust = SDK/"system/initramfs/etc/ssl"
            expected = {"./etc/ssl/"+p.relative_to(trust).as_posix(): p.read_bytes()
                        for p in trust.rglob("*") if p.is_file()}
            actual = {m.name: archive.extractfile(m).read() for m in archive
                      if m.name.startswith("./etc/ssl/")}
            if not expected or actual != expected:
                raise RuntimeError("system CA files differ from the reviewed SDK")
            live = ExfatFixture(archive.extractfile("./srvros.exfat").read())
            tree = ExfatFixture(archive.extractfile("./build.exfat.prefix").read())
    if live.read("etc/services/ca-refresh.svc") != (SDK/"system/ca-refresh.svc").read_bytes():
        raise RuntimeError("wrong CA refresh service policy")
    for program in ("bin/srvpkg", "bin/ca-refresh"):
        if b"TLS handshake or certificate verification failed" not in live.read(program):
            raise RuntimeError("missing HTTPS client in "+program)
    inputs = (SDK/"system/inputs").read_text().splitlines()
    for pair in inputs:
        src, dst = pair.split()
        if tree.read(dst) != (SDK/src.removeprefix("../")).read_bytes():
            raise RuntimeError("onboard source mismatch: "+dst)
    print("Verified system trust, refresh binaries and", len(inputs), "onboard inputs", flush=True)


def refresh_smoke(serial, wait):
    # The offline boot uses a disposable RAM profile and no update server.
    bundle = SDK/"system/initramfs/etc/ssl/certs/ca-certificates.crt"
    digest = hashlib.sha256(bundle.read_bytes()).hexdigest().encode()
    serial.sendall(b"run /fat/bin/sh\n")
    wait(b"srvsh ready", 30)
    wait(b" $ ", 30)
    for line, marker in (
        ("service ca-refresh check-config", b"ca-refresh config ok"),
        ("cat /etc/ssl/NOTICE", digest),
        ("srvpkg auto-refresh status", b"An active persistent profile is required."),
        ("export HOME=/fat/home/refresh-test", None),
        ("export SRVROS_DESKTOP_HOME=$HOME", None),
        ("export SRVROS_PROFILE_ID=12345678-1234-4234-8234-123456789abc", None),
        ("mkdir -p $HOME/.config/srvros/repository", None),
        ("srvpkg auto-refresh disable", b"Automatic catalog refresh disabled."),
        ("srvpkg auto-refresh enable", b"Initialize with srvpkg update"),
    ):
        serial.sendall(line.encode()+b"\n")
        if marker:
            wait(marker, 30)
        wait(b" $ ", 30)
    serial.sendall(b"exit\n")
    wait(b"srv> ", 30)


def boot_image(args, image, logs):
    logs.mkdir()
    def test(qmp, wait, serial, evidence, output):
        usb_session(output, image)
        refresh_smoke(serial, wait)
        boot(qmp, wait, serial, evidence, output)
    flags = [*(["-accel", "kvm"] if args.kvm else []), *ovmf_args(), "-nic", "none"]
    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, logs, Path(tmp), image, test, "2048M",
                  usb_boot=True, extra_devices=flags)
    print("Offline USB boot and desktop passed", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("evidence", type=Path)
    p.add_argument("--installed", type=Path, help="freshly built source disk before cloning")
    p.add_argument("--ca", type=Path, default=Path("/etc/ssl/certs/ca-certificates.crt"))
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--kvm", action="store_true")
    run(p.parse_args())
