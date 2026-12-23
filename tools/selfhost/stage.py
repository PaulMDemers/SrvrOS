"""Assemble the source-only transition disk tree. Never include build products."""
from pathlib import Path
import shutil
import subprocess
import sys

import libraries

here = Path(__file__).resolve().parent
sdk = Path("build/selfhost/sdk")
if sdk.exists():
    shutil.rmtree(sdk)
base = Path("build/ports/tinycc/sdk")
for name in ("include", "bootstrap"):
    shutil.copytree(base/name, sdk/name)
shutil.copyfile(base/"COPYING", sdk/"COPYING")
shutil.copytree("build/native-kernel/src", sdk/"kernel")
shutil.copytree("build/selfhost/system-src", sdk/"system")
subprocess.run([sys.executable, "ports/srvros/limine/prepare.py", sdk], check=True)
for name in ("ar", "gmake", "elftools"):
    subprocess.run([sys.executable, f"ports/srvros/{name}/stage.py", sdk/name], check=True)
libraries.stage(sdk)
for name in ("rebuild.sh", "toolchain.sh", "check.sh", "answer.s", "check.c"):
    shutil.copyfile(here/name, sdk/name)
shutil.copyfile(here/"workcc.c", sdk/"bootstrap/workcc.c")


def change(file, old, new):
    p = sdk/file
    src = p.read_text()
    if old not in src:
        raise RuntimeError(f"unexpected {p}: missing {old}")
    p.write_text(src.replace(old, new))


# The first compiler still defaults to the boot image's /fat/sdk/include.
# Build the new runtime and compiler against the checkout's headers.
change("bootstrap/Makefile", "$(CC_PREFIX)cc ", "$(CC_PREFIX)cc -I../include ")
for file in ("kernel/kbuild.c", "kernel/Makefile", "system/Makefile", "system/build.c"):
    change(file, "/fat/sdk/bootstrap/cc", "/build/sdk/bootstrap/workcc")
change("kernel/kbuild.c", '"-mno-sse"', '"-DSRVROS_SELFHOST", "-mno-sse"')
policy = (sdk/"system/initramfs/etc/ssl/ca-update.conf").is_file()
flags = "-DSRVROS_SELFHOST" + (" -DSRVROS_CA_POLICY" if policy else "")
change("system/Makefile", "-I. -o mkiso", flags+" -I. -o mkiso")
with (sdk/"system/Makefile").open("a") as makefile:
    makefile.write("\nusb: userbuild writer\n\t./mkiso usb\n")
change("system/mkiso.c", "/fat/sdk/system/", "/build/sdk/system/")
change("system/limine.conf", "srvros.ram-writable=on",
       "srvros.ram-writable=on srvros.build=ram srvros.virtio=on")

# This list copies itself along with the sources. It never includes a
# previous generation's compiler, runtime, binary tree, objects or ISO.
manifest = sdk/"system/inputs"
manifest.touch()
pairs = []
for p in sorted(sdk.rglob("*")):
    if not p.is_file():
        continue
    if p.suffix.lower() in (".efi", ".img", ".iso", ".elf", ".o", ".a", ".sys", ".bin", ".limlz") or p.read_bytes()[:4] == b"\x7fELF":
        raise ValueError(f"unexpected product {p}")
    src = "../" + p.relative_to(sdk).as_posix()
    dst = p.relative_to(sdk.parent).as_posix()
    if any(c.isspace() for c in src) or len(src)+len(dst)+2 >= 512:
        raise ValueError(p)
    pairs.append(f"{src} {dst}\n")
manifest.write_text("".join(pairs))
print("Self-host inputs", len(pairs))
