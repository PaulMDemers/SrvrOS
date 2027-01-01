"""Clone the published SrvrOS tree in the guest and build and boot a USB image."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tarfile
import tempfile

from check_native_apps import check_native_apps
from devkit.stage import ROOT, initialize_metadata, command as generate
from devkit_smoke import check_program
from exfat_test_image import ExfatFixture, check_clean_image
from git_https_smoke import devices, shell
from install_devkit_https import read_disk
from native_system_smoke import boot
from selfhost_smoke import (command, run_guest, ovmf_args, rebuild, rng_devices,
                            usb_session, verify_compilation)
import selfhost_usb

ARCHIVES = ("upstream/gcc/gcc-core-4.2.4.tar.bz2",
            "upstream/gdb/gdb-7.6.2.tar.bz2",
            "upstream/python3/Python-3.10.19.tar.xz")


def git(repo, *args):
    return subprocess.check_output(["git", "-C", ROOT/repo, *args])


def pins():
    commits = {"": git("", "rev-parse", "HEAD").decode().strip()}
    for path in ("userspace/apps", "userspace/widgets", "ports",
                 "ports/upstream/cjson", "ports/upstream/linenoise", "ports/upstream/zlib",
                 "ports/upstream/lua", "ports/upstream/awk"):
        parent = "ports" if path.startswith("ports/") else ""
        name = path.removeprefix(parent+"/")
        commits[path] = git(parent, "rev-parse", commits[parent]+":"+name).decode().strip()
    return commits


def second_device(disk):
    drive = f"if=none,id=second,file={disk},format=raw"
    return ["-drive", drive,
            "-device", "virtio-blk-pci,drive=second,disable-legacy=on"]


def sync_disks(serial, wait, volumes):
    for volume in volumes:
        command(serial, wait, "fsck "+volume, b"leaks=0 fat=0 errors=0 ok", 600)
    command(serial, wait, "sync", b"sync: complete", 600)


def verify_checkouts(disk, out, commits):
    """Compare every checked-out file with its committed Git blob after shutdown."""
    count = 0
    with read_disk(disk) as work, read_disk(out) as ports:
        for module, commit in commits.items():
            if module == "ports" or module.startswith("ports/"):
                fs, root = ports, module
            else:
                fs, root = work, "os/" + module if module else "os"
            for record in git(module, "ls-tree", "-rz", commit).split(b"\0"):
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
    disk = base/"work.exfat"
    out = disk if args.single_disk else base/"ports.exfat"
    work = "/out" if args.single_disk else "/devkit"
    option = " single" if args.single_disk else ""
    commits = pins()
    for path, commit in commits.items():
        print(commit, path or "SrvrOS", flush=True)
    # Start without tools, source trees or trust stores on any data disk.
    generate(ROOT/"tools/mk_exfat_image.py", disk, "--work-disk-1536m" if args.single_disk else "--work-disk")
    initialize_metadata(disk, mount=work)
    extra = devices(disk, args.kvm)
    if not args.single_disk:
        generate(ROOT/"tools/mk_exfat_image.py", out, "--work-disk-1g")
        extra += second_device(out)
    image = base/"srvros.img"

    def build(qmp, wait, serial, evidence, output):
        usb_session(output, args.image)
        command(serial, wait, "mount exfat virtio0 "+work, b"type=exfat mode=rw", 120)
        if not args.single_disk:
            command(serial, wait, "mount exfat virtio1 /out", b"type=exfat mode=rw", 120)
        # Keep serial input within the 127-byte monitor line and UART
        # queue. Expand the revision in the guest shell.
        run = shell(wait, serial, output)
        run("dhcp", "dhcp: 10.0.2.15")
        run("export PATH=/fat/bin:/")
        run("git --version", "git version 2.56.1.srvros")
        run("export revision=" + commits[""])
        run("git clone --revision=$revision https://github.com/PaulMDemers/SrvrOS.git "+work+"/os",
            timeout=7200)
        serial.sendall(b"exit\n")
        wait(b"srv> ", 30)
        native = "/fat/bin/sh "+work+"/os/tools/selfhost/native/"
        expected = [oid.encode() for oid in commits.values()]
        expected.extend(git("ports", "rev-parse", commits["ports"]+":"+name).strip()
                        for name in ARCHIVES)
        fetch = git("", "show", commits[""]+":tools/selfhost/native/fetch.sh")
        extra_pins = re.findall(rb"^git clone --revision=([0-9a-f]{40}) ", fetch, re.M)
        if len(extra_pins) != 3 or not check_program(serial, wait, output, native+"fetch.sh"+option,
                                                     expected+extra_pins+[b"NATIVE_FETCH_READY"]):
            raise RuntimeError("guest dependency checkout failed")
        print("Verified GitHub clone, submodules and upstream pins", flush=True)
        if not check_program(serial, wait, output, native+"prepare.sh"+option, []) or b"NATIVE_SDK_READY " not in output:
            raise RuntimeError("native preparation failed")
        print("Built SDK from native checkouts", flush=True)
        rebuild(wait, serial, output, usb=True, guest_manifests=True)
        command(serial, wait, "run /build/sdk/system/mkiso export-usb", b"USB exported ", 1800)
        sync_disks(serial, wait, ["/out"] if args.single_disk else ["/devkit", "/out"])

    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, base, Path(tmp), args.image.resolve(), build,
                  "3072M", usb_boot=True, extra_devices=extra)
    for volume in dict.fromkeys((disk, out)):
        print(check_clean_image(volume), flush=True)
    verify_checkouts(disk, out, commits)
    with read_disk(out) as fs:
        image.write_bytes(fs.read("srvros.img"))
    verify_refresh_image(image, (base/"serial.log").read_bytes(), args.reference)
    print("Guest USB image", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
    boot_image(args, image, base/"boot")
    check_onboard_clone(args, image, base/"clone", commits["ports/upstream/cjson"])


def check_onboard_clone(args, image, logs, revision):
    """Run Git and curl from the rebuilt USB with only volatile storage available."""
    logs.mkdir()

    def test(qmp, wait, serial, evidence, output):
        usb_session(output, image)
        run = shell(wait, serial, output)
        run("dhcp", "dhcp: 10.0.2.15")
        run("export PATH=/fat/bin:/")
        run("export revision="+revision)
        run("git clone --revision=$revision https://github.com/DaveGamble/cJSON.git /build/cjson",
            timeout=900)
        run("cd /build/cjson")
        run("git rev-parse HEAD", revision)
        run("export source=https://raw.githubusercontent.com/DaveGamble/cJSON")
        run("curl -q -fsS -o /build/raw $source/$revision/LICENSE", timeout=240)
        run("cmp /build/raw LICENSE")
        # Use just the first unrelated root for a negative certificate check.
        cert = ROOT/"initramfs/etc/ssl/certs/ca-certificates.crt"
        lines = cert.read_bytes().splitlines().index(b"-----END CERTIFICATE-----") + 1
        run(f"head -n {lines} /etc/ssl/certs/ca-certificates.crt > /build/one.crt")
        run("curl -q -fsS --cacert /build/one.crt -o /build/bad $source/$revision/LICENSE", status=60)
        serial.sendall(b"exit\n")
        wait(b"srv> ", 30)
        command(serial, wait, "fsck /build", b"leaks=0 fat=0 errors=0 ok", 180)

    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, logs, Path(tmp), image, test, "3072M",
                  usb_boot=True, extra_devices=devices(None, args.kvm))
    print("Rebuilt USB cloned cJSON and checked curl TLS with no data disks", flush=True)


def verify_refresh_image(image, output, reference=None, gcc=False):
    with tempfile.TemporaryDirectory() as tmp:
        files = Path(tmp)/"usb"
        selfhost_usb.extract(image, files)
        with tarfile.open(files/"initramfs.tar") as archive:
            trust = ROOT/"initramfs/etc/ssl"
            expected = {"./etc/ssl/"+p.relative_to(trust).as_posix(): p.read_bytes()
                        for p in trust.rglob("*") if p.is_file()}
            actual = {m.name: archive.extractfile(m).read() for m in archive
                      if m.name.startswith("./etc/ssl/")}
            if not expected or actual != expected:
                raise RuntimeError("system CA files differ from the checkout")
            live = ExfatFixture(archive.extractfile("./srvros.exfat").read())
            tree = ExfatFixture(archive.extractfile("./build.exfat.prefix").read())
    check_native_apps(live)
    if gcc:
        installed = {}
        for record in tree.read("sdk/system/files").decode().splitlines():
            src, dest = record.split()
            if not dest.startswith("apps/"):
                continue
            data = live.read(dest)
            expected = live.read(src) if src.startswith("bin/") else tree.read("sdk/system/" + src)
            if not data or data != expected or dest in installed:
                raise RuntimeError("wrong bundle payload: " + dest)
            installed[dest] = data
        apps = set()
        for path, data in installed.items():
            if path.endswith("/Contents/manifest.json"):
                app = json.loads(data)
                entry = path.removesuffix("manifest.json") + app["entry"]
                elf = installed.get(entry, b"")
                if not elf.startswith(b"\x7fELF\x02\x01") or app["id"] in apps:
                    raise RuntimeError("invalid application entry: " + entry)
                phoff, = struct.unpack_from("<Q", elf, 32)
                size, count = struct.unpack_from("<HH", elf, 54)
                headers = (struct.unpack_from("<II", elf, phoff + i*size) for i in range(count))
                # PT_GNU_STACK must agree with the kernel's read/write, NX stack.
                if [flags for kind, flags in headers if kind == 0x6474e551] != [6]:
                    raise RuntimeError("unexpected application stack flags: " + entry)
                apps.add(app["id"])
        if not {"srvros.sketch", "srvros.terminal"} <= apps:
            raise RuntimeError("missing development bundles")
        print("Verified", len(apps), "application bundles", flush=True)
    for service in ("ca-refresh", "system-update"):
        if live.read(f"etc/services/{service}.svc") != tree.read(f"sdk/system/{service}.svc"):
            raise RuntimeError(f"wrong {service} service policy")
    if (b"/etc/ssl/certs/ca-certificates.crt" not in live.read("bin/git") or
            b"SELFHOST_GIT_HTTPS" not in output.splitlines()):
        raise RuntimeError("missing onboard Git HTTPS build or system trust path")
    if (b"/etc/ssl/certs/ca-certificates.crt" not in live.read("bin/curl") or
            b"SELFHOST_CURL_HTTPS" not in output.splitlines()):
        raise RuntimeError("missing onboard curl build or system trust path")
    for program in ("bin/srvpkg", "bin/ca-refresh", "bin/system-update"):
        if b"TLS handshake or certificate verification failed" not in live.read(program):
            raise RuntimeError("missing HTTPS client in "+program)
    inputs = tree.read("sdk/system/inputs").decode().splitlines()
    if f"NATIVE_SDK_READY {len(inputs)} files".encode() not in output.splitlines():
        raise RuntimeError("wrong onboard source count")
    seen = set()
    for pair in inputs:
        src, dst = pair.split()
        if (not src.startswith("../") or dst != "sdk/"+src[3:] or
                ".." in dst or dst in seen or dst.endswith((".o", ".a", ".efi", ".bin", ".img"))):
            raise RuntimeError("invalid SDK input "+pair)
        seen.add(dst)
        data = tree.read(dst)
        if data.startswith(b"\x7fELF"):
            raise RuntimeError("unexpected ELF in sources "+dst)
        if reference and data != (reference/src[3:]).read_bytes():
            raise RuntimeError("onboard source mismatch: "+dst)
    for path in ("bootstrap/tinycc/libtcc.c", "bios/boot.c", "uefi/boot.c", "nasm/nasm.c",
                 "gmake/main.c", "system/mbedtls/library/ssl_tls.c", "net/build.sh",
                 "system/git/git.c", "system/git/srvr-https.c", "system/git/zlib/inflate.c",
                 "system/curl/lib/vtls/mbedtls.c", "system/inputs"):
        if "sdk/"+path not in seen:
            raise RuntimeError("missing source "+path)
    verify_compilation(output, {p: tree.read("sdk/"+p) for p in ("kernel/sources","system/commands")}, gcc=gcc)
    if reference and tree.read("sdk/system/inputs") != (reference/"system/inputs").read_bytes():
        raise RuntimeError("reference source list differs")
    print("Verified system trust, refresh binaries and", len(inputs), "onboard inputs", flush=True)


def refresh_smoke(serial, wait):
    # The offline boot uses a disposable RAM profile and no update server.
    bundle = ROOT/"initramfs/etc/ssl/certs/ca-certificates.crt"
    digest = hashlib.sha256(bundle.read_bytes()).hexdigest().encode()
    serial.sendall(b"run /fat/bin/sh\n")
    wait(b"srvsh ready", 30)
    wait(b" $ ", 30)
    for line, marker in (
        ("/fat/bin/git --version", b"git version 2.56.1.srvros"),
        ("/fat/bin/curl -q --version", b"curl 8.24.0"),
        ("service ca-refresh check-config", b"ca-refresh config ok"),
        ("service system-update check-config", b"system-update config ok"),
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
    flags = [*(["-accel", "kvm"] if args.kvm else []), *ovmf_args(), *rng_devices(), "-nic", "none"]
    with tempfile.TemporaryDirectory() as tmp:
        run_guest(args.qemu, None, logs, Path(tmp), image, test, "2048M",
                  usb_boot=True, extra_devices=flags)
    print("Offline USB boot and desktop passed", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("evidence", type=Path)
    p.add_argument("--single-disk", action="store_true",
                   help="clone all sources and export the image on one fresh 1.5 GiB volume at /out")
    p.add_argument("--reference", type=Path, help="optional SDK for comparison after shutdown only")
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--kvm", action="store_true")
    run(p.parse_args())
