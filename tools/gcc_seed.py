"""Add the local Clang bootstrap compiler to a copy of a self-hosted UEFI image."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

from selfhost_usb import esp_extent

ROOT = Path(__file__).resolve().parents[1]


def pack(clang, dest):
    llvm = clang / "usr/lib/llvm-14"
    sources = {"bin/clang++": clang / "clang++"}
    for name, path in (("builtin", llvm / "lib/clang/14.0.6/include"),
                       ("cxx", llvm / "include/c++/v1")):
        if not path.is_dir():
            raise FileNotFoundError(path)
        for f in path.rglob("*"):
            if f.is_file():
                sources[name + "/" + str(f.relative_to(path))] = f
    for package in (ROOT / "ports/srvros/clang/archives").read_text().splitlines():
        name = package.split()[1].split("_")[0]
        sources["licenses/" + name + ".txt"] = clang / "usr/share/doc" / name / "copyright"
    sources["licenses/gcc-15-base.txt"] = Path("/usr/share/doc/gcc-15-base/copyright")
    with tarfile.open(dest, "w:xz", format=tarfile.GNU_FORMAT) as archive:
        for name, src in sorted(sources.items()):
            member = tarfile.TarInfo(name)
            member.mode = 0o755 if name == "bin/clang++" else 0o644
            member.size = src.stat().st_size
            with src.open("rb") as data:
                archive.addfile(member, data)


def sync_fsinfo(work, offset):
    # mcopy only updates the primary FAT32 allocation hints.
    with work.open("r+b") as disk:
        disk.seek(offset + 512)
        hints = disk.read(512)
        disk.seek(offset + 7 * 512)
        disk.write(hints)
    esp_extent(work)


def bundle(image, seed, output):
    if output.exists():
        raise FileExistsError(output)
    offset = esp_extent(image)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        work = Path(tmp) / "boot.img"
        init = Path(tmp) / "initramfs.tar"
        shutil.copyfile(image, work)
        volume = f"{work}@@{offset}"
        entry = "::/boot/initramfs.tar"
        subprocess.run(["mcopy", "-i", volume, entry, init], check=True)
        with tarfile.open(init, "a") as archive:
            if any(m.name.lstrip("./") == "clang.tar.xz" for m in archive):
                raise ValueError("Clang seed already installed")
            member = tarfile.TarInfo("./clang.tar.xz")
            member.size = seed.stat().st_size
            member.mode = 0o444
            with seed.open("rb") as data:
                archive.addfile(member, data)
        subprocess.run(["mcopy", "-o", "-i", volume, init, entry], check=True)
        sync_fsinfo(work, offset)
        work.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        seed = Path(directory) / "clang.tar.xz"
        pack(ROOT / "build/clang", seed)
        bundle(args.image, seed, args.output)
