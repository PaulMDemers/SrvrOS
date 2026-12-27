"""Build a private x86-64 Q35 diagnostic from the v11.4.1 release tarball."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent
SOURCE = "8eab0103c55bf4c268079a17dd1c2586c87dbbb3ed9037626aa6fbabeedd79db"


def prepare(tarball, output):
    if hashlib.sha256(tarball.read_bytes()).hexdigest() != SOURCE:
        raise ValueError("Expected the upstream Limine v11.4.1 .tar.xz release")
    output.mkdir()
    with tarfile.open(tarball) as archive:
        archive.extractall(output, filter="data")
    src = output / "limine-11.4.1"
    misc = src / "common/lib/misc.c"
    text = misc.read_text()
    start = "bool efi_exit_boot_services(void) {"
    success = '    asm volatile ("cli" ::: "memory");'
    if text.count(start) != 1 or text.count(success) != 1 or not (
            text.index(start) < text.index("gBS->ExitBootServices(") <
            text.index("goto retry;", text.index(start)) < text.index(success)):
        raise ValueError("Unexpected EFI exit path")
    misc.write_text(text.replace(start, '#include "probe.h"\n\n' + start)
                    .replace(success, success + '\n    q35_after_exit(retries + 1);'))
    for header in ("probe.h", "record.h"):
        shutil.copyfile(HERE / header, misc.parent / header)
    compare = (HERE.parent / "same_boot/compare.h").read_text()
    (misc.parent / "compare.h").write_text(compare.replace('../../../kernel/diagnostics/', ''))
    shutil.copyfile(HERE.parents[2] / "kernel/diagnostics/pro121_vtd_sample.h",
                    misc.parent / "pro121_vtd_sample.h")
    build = output / "obj"
    build.mkdir()
    subprocess.run([src / "configure", "--enable-uefi-x86-64"], cwd=build,
                   env=dict(os.environ, TOOLCHAIN_FOR_TARGET=""), check=True)
    subprocess.run(["make", "-j2"], cwd=build, check=True)
    print("Q35 only:", build / "bin/BOOTX64.EFI")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tarball", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    prepare(args.tarball, args.output.resolve())
