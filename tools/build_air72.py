"""Build the three J113 diagnostic stages in an isolated coreboot tree."""
import argparse
import binascii
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/air72"
BOARD = ROOT / "boot/air72"
CB = "f00ce1b8831e232ba8504a3b868e399d6e64b7ca"
VB = "f691f7675d46c8f4726146803543a095b68477c5"
INPUTS = {
    "06-3d-04": ("https://raw.githubusercontent.com/intel/Intel-Linux-Processor-Microcode-"
                 "Data-Files/microcode-20250512/intel-ucode/06-3d-04",
                 "33c8eb1ab12d4d901711c91a0858937edb811c40358d2fd7ce502bb5e01149eb"),
    "cb.tgz": (f"https://codeload.github.com/coreboot/coreboot/tar.gz/{CB}",
               "20ef73a46c6a04829f0e43953a07cc40b80f671d632e59ef14b2fe0317ac3875"),
    "vb.tgz": (f"https://codeload.github.com/coreboot/vboot/tar.gz/{VB}",
               "186639f0479c53ea53b50cca5ced001431ae07a02e7cb814d878a1610abbb8b5"),
    "samus.img": ("https://www.mrchromebox.tech/files/firmware/full_rom/MrChromebox-2609.3/"
                  "coreboot_edk2-samus-mrchromebox_20261027.rom",
                  "797f889006edb5c449501aa31caae3bd3ec538733be3b9464f9b3b3c6a9996c5"),
}
MRC = "96b15aae46f4ba8b59685b5b937350b31850ca400806ea4252ee5d749e780631"
SPD = "4ae8649fe25112a4f108e5ece54bfd425b1378a166f0f3d2a3af70a4d6433425"


def check(data, digest):
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"input mismatch, expected SHA-256 {digest}")


def inputs(fetch):
    OUT.mkdir(parents=True, exist_ok=True)
    for name, (url, digest) in INPUTS.items():
        path = OUT / name
        if not path.exists() and fetch:
            with urllib.request.urlopen(url, timeout=90) as stream:
                data = stream.read(192 << 20)
            check(data, digest)
            path.write_bytes(data)
        check(path.read_bytes(), digest)


def unpack(name, target, prefix):
    with tarfile.open(OUT/name) as archive:
        for member in archive:
            if not member.name.startswith(prefix + "/"):
                continue
            member.name = member.name[len(prefix)+1:]
            if member.name:
                archive.extract(member, target, filter="data")


def replace(path, old, new):
    text = path.read_text()
    if text.count(old) != 1:
        raise ValueError(f"unexpected coreboot source {path}")
    path.write_text(text.replace(old, new))


def prepare(tree):
    unpack("cb.tgz", tree, f"coreboot-{CB}")
    unpack("vb.tgz", tree/"3rdparty/vboot", f"vboot-{VB}")
    # Only this private build uses the board's romstage and post-CAR entry.
    north = tree/"src/northbridge/intel/broadwell/Makefile.mk"
    for file in ("raminit.c", "romstage.c"):
        replace(north, f"romstage-y += {file}\n", "")
    replace(tree/"src/arch/x86/Makefile.mk", "postcar-y += postcar.c\n", "")
    dest = tree/"src/mainboard/apple/macbookair7_2"
    shutil.copytree(BOARD/"board", dest, dirs_exist_ok=True)
    (dest/"census.S").write_text("#define SRVROS_AIR72_CAR\n" +
                                 (ROOT/"boot/reset-owner/entry.S").read_text())
    (dest/"srvros").mkdir(exist_ok=True)
    for file in ("display_access", "intel_boot_claim"):
        shutil.copyfile(ROOT/f"kernel/src/{file}.c", dest/f"{file}.c")
    for file in ("display_access", "intel_boot_claim", "pci"):
        shutil.copyfile(ROOT/f"kernel/include/srvros/{file}.h", dest/f"srvros/{file}.h")
    shutil.copyfile(tree/"3rdparty/vboot/firmware/2lib/2sha256.c", dest/"sha256.c")
    spd = bytes.fromhex((tree/"src/mainboard/google/glados/spd/"
                         "micron_8GiB_dimm_MT52L512M32D2PF.spd.hex").read_text())
    check(spd, SPD)
    if (len(spd) != 256 or binascii.crc_hqx(spd[:117], 0) != int.from_bytes(spd[126:128], "little")
            or spd[117:119] != b'\x80\x2c' or spd[128:146] != b'MT52L512M32D2PF-10'):
        raise ValueError("incompatible memory descriptor")
    (dest/"micron.inc").write_text(",".join(map(str, spd)) + "\n")
    patch = (OUT/"06-3d-04").read_bytes()
    hdr = struct.unpack_from("<12I", patch)
    if (hdr[:2] != (1, 0x2f) or hdr[3] != 0x306d4 or hdr[5:7] != (1, 0xc0) or
            hdr[7] + 48 != len(patch) or hdr[8] != len(patch) or
            sum(v for v, in struct.iter_unpack("<I", patch)) & 0xffffffff):
        raise ValueError("incompatible Broadwell microcode")
    (tree/"06-3d-04").write_bytes(patch)
    # Extract just one fixed raw CBFS component, never the donor firmware layout.
    image = (OUT/"samus.img").read_bytes()
    off = len(image) - 0x60000
    if struct.unpack_from(">8s4I8s", image, off-64) != (
            b"LARCHIVE", 0x3669c, 0x61, 0, 64, b"mrc.bin\0"):
        raise ValueError("wrong MRC file structure")
    mrc = image[off:off+0x3669c]
    check(mrc, MRC)
    (tree/"mrc.bin").write_bytes(mrc)


def build(tree):
    # Keep the upstream build and submodule discovery outside the parent git repo.
    prepare(tree)
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(OUT), UPDATED_SUBMODULES="1")
    local = OUT/"local/usr"
    lib = local/"lib/x86_64-linux-gnu"
    if local.exists():
        env["PATH"] = f"{local}/bin:" + env["PATH"]
        env["LD_LIBRARY_PATH"] = f"{lib}:" + env.get("LD_LIBRARY_PATH", "")
        env["LIBRARY_PATH"] = str(lib)
        env["HOSTCFLAGS"] = f"-I{local}/include -I{local}/include/x86_64-linux-gnu"
        env["HOSTLDFLAGS"] = f"-L{lib}"
    options = []
    runtime = list((local/"lib/gcc/x86_64-linux-gnu").glob("*/32/libgcc.a"))
    if runtime:
        options.append("GCC_COMPILER_RT_x86_32=" + str(runtime[0]))
    subprocess.run(["make", "defconfig", f"KBUILD_DEFCONFIG={BOARD}/defconfig"],
                   cwd=tree, env=env, check=True)
    stages = ["bootblock", "romstage", "postcar"]
    subprocess.run(["make", "-j3", *options, "build/cpu_microcode_blob.bin",
                    *(f"build/cbfs/fallback/{s}.elf" for s in stages)],
                   cwd=tree, env=env, check=True)
    ucode = Path("build/cpu_microcode_blob.bin")
    check((tree/ucode).read_bytes(), INPUTS["06-3d-04"][1])
    config = (tree/".config").read_text().splitlines()
    for option in ("NO_GFX_INIT", "PAYLOAD_NONE", "CPU_MICROCODE_CBFS_EXTERNAL_BINS",
                   "CPU_INTEL_FIRMWARE_INTERFACE_TABLE", "BROADWELL_LPDDR3"):
        if f"CONFIG_{option}=y" not in config:
            raise ValueError(f"missing board configuration {option}")
    dest = OUT/"port"
    files = [ucode, Path("mrc.bin"), Path("build/fmap.fmap"), Path(".config")]
    for s in stages:
        path = tree/f"build/cbfs/fallback/{s}.debug"
        symbols = subprocess.check_output(["nm", path], text=True)
        if " T air72_census" not in symbols or " T run_ramstage" in symbols:
            raise ValueError(f"wrong control path in {path}")
        files.extend([path.relative_to(tree), path.with_suffix(".elf").relative_to(tree)])
        print(s, hashlib.sha256(path.with_suffix(".elf").read_bytes()).hexdigest())

    for name in files:
        (dest/name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(tree/name, dest/name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fetch", action="store_true", help="download missing pinned inputs")
    inputs(parser.parse_args().fetch)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        build(Path(tmp))
