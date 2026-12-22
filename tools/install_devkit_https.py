"""Install a guest-built HTTPS SDK on a private copy of the consolidated disk."""
import argparse
from contextlib import contextmanager
import mmap
from pathlib import Path
import shutil
import tempfile

from devkit.stage import HERE, ROOT, command as generate
from devkit_smoke import check_program
from exfat_test_image import ExfatFixture, check_clean_image
from selfhost_smoke import command, run_guest, ovmf_args, UEFI_LOADER


@contextmanager
def read_disk(image):
    with image.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        disk = ExfatFixture(data[:512])
        disk.data = data
        yield disk


def package(disk, target):
    # Materialize only the libraries, public headers, notices and commands.
    # The build volume's repository and test CA never enter the package.
    def headers(folder):
        for name, entry in disk.entries(disk.read("sdk/" + folder)):
            if not name or name in (".", "..") or "/" in name or "\\" in name:
                raise ValueError("invalid SDK name")
            path = folder + "/" + name
            if entry[4] & 16:
                yield from headers(path)
            else:
                yield path

    files = ["curl/libcurl.a", "curl/probe.c", "curl/COPYING", "mbedtls/LICENSE",
             "mbedtls/libmbedtls.a", "mbedtls/libmbedx509.a", "mbedtls/libmbedcrypto.a",
             "certs.pem", "bin/git", "bin/httpsget", "git/sha1dc/LICENSE.txt", *headers("curl/include"),
             *headers("mbedtls/include")]
    for rel in files:
        dest = target/("sha1dc.txt" if rel == "git/sha1dc/LICENSE.txt" else rel.removeprefix("bin/"))
        dest.parent.mkdir(exist_ok=True, parents=True)
        data = disk.read("sdk/"+rel)
        if rel.startswith("bin/") and not data.startswith(b"\x7fELF"):
            raise ValueError("missing guest executable " + rel)
        if rel.endswith(".a") and not data.startswith(b"!<arch>\n"):
            raise ValueError("missing archive " + rel)
        dest.write_bytes(data)
    shutil.copyfile(HERE/"https-install.sh", target/"install.sh")
    return files


def install(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    work = base/"work.exfat"
    shutil.copyfile(args.combined, work)

    def guest(qmp, wait, serial, evidence, output):
        if UEFI_LOADER not in output:
            raise RuntimeError("missing UEFI boot")
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 180)
        command(serial, wait, "mount exfat virtio1 /addon", b"type=exfat mode=", 180)
        if not check_program(serial, wait, output, "/fat/bin/sh /addon/sdk/install.sh",
                             [b"GIT_HTTPS_INSTALLED"]):
            raise RuntimeError("guest installation failed")
        command(serial, wait, "fsck /devkit", b"leaks=0 fat=0 errors=0 ok", 180)
        command(serial, wait, "sync", b"sync: complete", 180)

    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        with read_disk(args.https) as src, read_disk(work) as dst:
            for name in ("bin/cc", "lib/crt.o", "lib/libc.a", "lib/libsrvrui.a"):
                if src.read("sdk/"+name) != dst.read("sdk/"+name):
                    raise RuntimeError("unmatched toolchains: " + name)
            files = package(src, tmp/"sdk")
        addon = tmp/"addon.exfat"
        generate(ROOT/"tools/mk_exfat_image.py", addon, "--sdk="+str(tmp/"sdk"))
        devices = [*(["-accel", "kvm"] if args.kvm else []), *ovmf_args(), "-nic", "none"]
        for name, disk in (("kit", work), ("addon", addon)):
            devices.extend(["-drive", f"if=none,id={name},format=raw,file={disk}",
                            "-device", f"virtio-blk-pci,drive={name},disable-legacy=on"])
        run_guest(args.qemu, None, base, tmp, args.image.resolve(), guest,
                  "1536M", usb_boot=True, extra_devices=devices)
        with read_disk(args.https) as src, read_disk(work) as dst:
            for name in files:
                if src.read("sdk/"+name) != dst.read("sdk/"+name):
                    raise RuntimeError("changed during installation: " + name)
    print(check_clean_image(work))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ("image", "combined", "https", "evidence"):
        p.add_argument(arg, type=Path)
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--kvm", action="store_true")
    install(p.parse_args())
