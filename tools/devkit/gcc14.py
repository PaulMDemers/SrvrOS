"""Extract the installed GCC 14 profile from a trusted native rebuild volume."""
from pathlib import Path
import hashlib

from install_devkit_https import read_disk


def package(build, dest):
    """Select runtime files only. Never copy the build tree or host binaries."""
    receipt = {}
    for line in (build / "receipt").read_text().splitlines():
        if line.startswith(("stage2/", "work/")):
            name, length, digest = line.split()
            receipt[name] = int(length), digest

    with read_disk(build / "work.exfat") as disk:
        def copy(name, tree=False, verify=False):
            data = disk.read("sdk/" + name)
            path = dest / name
            if tree:
                for leaf, item in disk.entries(data):
                    if not leaf or leaf in (".", "..") or "/" in leaf or "\\" in leaf:
                        raise ValueError("invalid toolchain path")
                    copy(name + "/" + leaf, bool(item[4] & 16))
                return
            if verify and receipt.get(name) != (len(data), hashlib.sha256(data).hexdigest()):
                raise ValueError("native build receipt mismatch for " + name)
            if name.endswith(".a") and not data.startswith(b"!<arch>\n"):
                raise ValueError("invalid archive " + name)
            if name.startswith(("stage2/", "sdk/bin/")) and not data.startswith(b"\x7fELF"):
                raise ValueError("invalid executable " + name)
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(data)

        for name in ("work/include", "work/cxx", "sdk/include", "sdk/licenses"):
            copy(name, tree=True)
        for name in ("stage2/gcc", "stage2/g++", "stage2/cc1", "stage2/cc1plus",
                     "work/libstdc++.a", "work/libgcc.a"):
            copy(name, verify=True)
        for name in ("work/hosted.o", "work/hosted.ld", "work/posix-stdio.o", "work/posix-wchar.o",
                     "sdk/bin/gas", "sdk/bin/gld", "sdk/lib/crt0.o", "sdk/lib/libsrvros.a",
                     "sdk/lib/libz.a"):
            copy(name)
        for name in ("COPYING", "COPYING.LIB", "COPYING3", "COPYING3.LIB", "COPYING.RUNTIME"):
            copy("src/" + name)


def binutils(volume, dest):
    """Use a trusted build from the native Binutils profile."""
    with read_disk(volume) as disk:
        for command in ("gas", "gld"):
            data = disk.read("sdk/newbfd/bin/" + command)
            if not data.startswith(b"\x7fELF") or b"2.45.1" not in data:
                raise ValueError("missing native Binutils 2.45.1 " + command)
            (dest / "sdk/bin" / command).write_bytes(data)
        for name in ("COPYING", "COPYING3", "COPYING.LIB", "COPYING3.LIB"):
            (dest / "sdk/licenses" / ("binutils245." + name)).write_bytes(
                disk.read("sdk/newbfd/" + name))
