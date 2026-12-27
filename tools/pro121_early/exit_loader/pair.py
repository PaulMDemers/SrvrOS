"""Run the Pro CPU mapping matrix in a private Limine build on Q35/KVM."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path[:0] = [str(HERE), str(HERE.parent)]
from build import SOURCE
import cpu_pair_exit as pair

CONFIG = b"timeout: 0\n\n/Paired CPU paths\n    protocol: limine\n    path: boot():/srvros.elf\n"


def prepare(archive, folder):
    pair.require(hashlib.sha256(archive.read_bytes()).hexdigest() == SOURCE, "Wrong Limine release")
    folder.mkdir()
    with tarfile.open(archive) as tar:
        tar.extractall(folder, filter="data")
    src = folder / "limine-11.4.1"
    common = src / "common"
    misc = common / "lib/misc.c"
    text = misc.read_text()
    # Refuse a rejected key. This fixture does not reuse the test root or
    # handle partial shutdown by trying to register a second notification.
    for anchor, insertion in (
            ("bool efi_exit_boot_services(void) {", '#include "pair_vm.h"\n\n@'),
            ("    bli_on_boot();", "@\n    pair_prepare();"),
            ("    // Be gone, UEFI!", "    if (status || retries) pair_end(6);\n    pair_start();\n@"),
            ("    status = gBS->ExitBootServices(efi_image_handle, efi_mmap_key);",
             "@\n    if (status) pair_end(7);"),
            ('    asm volatile ("cli" ::: "memory");', '@\n    pair_after_exit();')):
        pair.require(text.count(anchor) == 1, "Unrecognized exit site")
        text = text.replace(anchor, insertion.replace("@", anchor))
    misc.write_text(text)
    shutil.copyfile(HERE / "pair_vm.h", misc.parent / "pair_vm.h")
    handoff = ROOT / "boot/pro121-handoff"
    name = "cpu_mapping_vm_io.h"
    shutil.copyfile(handoff / name, common / name)
    (common / "cpu_pair_exit_vm.c").write_text(
        (handoff / "cpu_pair_exit_vm.c").read_text().replace(
            '#include "cpu_mapping.c"', (handoff / "cpu_mapping.c").read_text()))
    (common / "srvros").mkdir()
    shutil.copyfile(ROOT / "kernel/include/srvros/x86_cache.h", common / "srvros/x86_cache.h")
    shutil.copyfile(ROOT / "kernel/src/x86_cache.c", common / "x86_cache.c")
    obj = folder / "obj"
    obj.mkdir()
    subprocess.run([src / "configure", "--enable-uefi-x86-64"], cwd=obj,
                   env=dict(os.environ, TOOLCHAIN_FOR_TARGET=""), check=True)
    subprocess.run(["make", "-j2"], cwd=obj, check=True)


def make_disk(folder, kernel):
    (folder / "limine.conf").write_bytes(CONFIG)
    shutil.copyfile(kernel, folder / "srvros.elf")
    with (folder / "esp").open("xb") as f:
        f.truncate(64 << 20)
    for cmd in (["mformat", "-i", "esp", "::"], ["mmd", "-i", "esp", "::EFI", "::EFI/BOOT"],
                ["mcopy", "-i", "esp", "obj/bin/BOOTX64.EFI", "::EFI/BOOT/BOOTX64.EFI"],
                ["mcopy", "-i", "esp", "limine.conf", "srvros.elf", "::"]):
        subprocess.run(cmd, cwd=folder, check=True)
    (folder / "cases").mkdir()


def check_layout(folder):
    code = (folder / "obj/bin/BOOTX64.EFI").read_bytes()
    for name, expected in (("EFI/BOOT/BOOTX64.EFI", code), ("limine.conf", CONFIG),
                           ("srvros.elf", (folder / "srvros.elf").read_bytes())):
        pair.require(subprocess.check_output(["mtype", "-i", "esp", "::/" + name],
                                             cwd=folder) == expected, f"Wrong {name}")
    elf = folder / "obj/common-uefi-x86-64/limine.elf"
    lines = subprocess.check_output(["nm", "--defined-only", elf], text=True).splitlines()
    symbols = {cols[2]: int(cols[0], 16) for cols in map(str.split, lines) if len(cols) == 3}
    success, hook = verify_calls(code, symbols)
    # Corrupt one byte at a time in RAM only. No mutated code is staged.
    for pos in (*range(success - 50, success + 6), *range(hook, hook + 9)):
        bad = bytearray(code)
        bad[pos] ^= 1
        try:
            verify_calls(bad, symbols)
        except ValueError:
            continue
        raise ValueError(f"Missed instruction change at {pos:#x}")
    print("Limine", hashlib.sha256(code).hexdigest(), f"CLI={success:#x} hook={hook:#x}", flush=True)


def verify_calls(code, symbols):
    def reference(pos, prefix, symbol):
        end = pos + len(prefix) + 4
        pair.require(code[pos:end-4] == prefix and
                     end + int.from_bytes(code[end-4:end], "little", signed=True) == symbols[symbol],
                     f"Wrong reference to {symbol}")

    # GCC 15. Successful ExitBootServices skips pair_end(7) and immediately
    # disables interrupts. The only intervening code is a frame prologue.
    path = bytes.fromhex("ff90e8000000 4883c420 4885c0 740a bf07000000")
    site = code.index(path)
    pair.require(code.count(path) == 1 and 0 < site - symbols["efi_exit_boot_services"] < 1024,
                 "Unexpected EFI exit code")
    reference(site - 25, bytes.fromhex("488b05"), "gBS")
    pair.require(code[site-18:site-14] == bytes.fromhex("4883ec20"), "Unexpected EFI call setup")
    reference(site - 14, bytes.fromhex("488b15"), "efi_mmap_key")
    reference(site - 7, bytes.fromhex("488b0d"), "efi_image_handle")
    reference(site + len(path), b"\xe8", "pair_end")
    success = site + len(path) + 5
    pair.require(code[success] == 0xfa, "Missing CLI")
    reference(success + 1, b"\xe8", "pair_after_exit")
    hook = symbols["pair_after_exit"]
    pair.require(code[hook:hook+4] == bytes.fromhex("554889e5"), "Unexpected return hook")
    reference(hook + 4, b"\xe8", "observe_return")
    return success, hook


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--archive", type=Path, help="upstream limine-11.4.1.tar.xz")
    action.add_argument("--replay", action="store_true")
    args = parser.parse_args()
    folder = args.folder.resolve()
    if not args.replay:
        prepare(args.archive, folder)
        make_disk(folder, ROOT / "build/kernel/srvros.elf")
    check_layout(folder)
    matches = full = 0
    for i, case in enumerate(pair.CASES):
        if not args.replay:
            pair.run(folder, i)
        paired, whole = pair.check_log(folder, i)
        matches += paired
        full += whole
        print(f"{case}: pair={int(paired)} whole={int(whole)} restored=1 grants=0", flush=True)
    print(f"PASS {len(pair.CASES)} loader exits, {matches} matching pairs, {full} matching full maps")


if __name__ == "__main__":
    main()
