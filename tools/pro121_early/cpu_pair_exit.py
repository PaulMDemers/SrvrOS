"""Run or replay the paired CPU-path EFI exit tests. Single-vCPU KVM only."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess

CASES = (
    "separate", "shared", "direct-ro", "alternate-ro", "direct-nx", "alternate-nx",
    "alternate-user", "direct-uc", "alternate-uc", "direct-same-type", "alternate-same-type",
    "lost-direct", "lost-alternate", "third", "moved", "repointed", "between", "transient",
    "lost-both",
)
TARGET = 0xfed91000
HIGH = 0xffff8000fed91000
NX = 1 << 63
LEAF = 0xfec00083
UEFI = Path("/usr/share/OVMF")


def require(cond, why):
    if not cond:
        raise ValueError(why)


def build(folder):
    folder.mkdir()
    source = Path("boot/pro121-handoff/cpu_pair_exit_vm")
    subprocess.run(["build/tooling/zig/zig", "build-exe", "-target", "x86_64-uefi",
                    "-O", "ReleaseSmall", "-I", "kernel/include", source.with_suffix(".c"),
                    "kernel/src/x86_cache.c", "-Mroot=" + str(source.with_suffix(".zig")),
                    "-femit-bin=" + str(folder / "pair.efi")], check=True)
    with (folder / "esp").open("xb") as f:
        f.truncate(32 << 20)
    for cmd in (["mformat", "-i", "esp", "::"], ["mmd", "-i", "esp", "::EFI", "::EFI/BOOT"],
                ["mcopy", "-i", "esp", "pair.efi", "::EFI/BOOT/BOOTX64.EFI"]):
        subprocess.run(cmd, cwd=folder, check=True)
    (folder / "cases").mkdir()


def run(folder, index):
    d = folder / "cases" / str(index)
    d.mkdir()
    shutil.copyfile(UEFI / "OVMF_VARS_4M.fd", d / "vars")
    cmd = ["qemu-system-x86_64", "-no-reboot", "-accel", "kvm", "-cpu", "host",
           "-machine", "q35", "-m", "512", "-smp", "1", "-nodefaults", "-device", "VGA",
           "-display", "none", "-nic", "none", "-chardev", "file,id=rec,path=log",
           "-device", f"isa-debugcon,iobase=0xe9,chardev=rec,readback={160+index}",
           "-serial", "file:serial", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
           "-drive", f"if=pflash,format=raw,readonly=on,file={UEFI}/OVMF_CODE_4M.fd",
           "-drive", "if=pflash,format=raw,file=vars",
           "-drive", "if=virtio,file=../../esp,format=raw,snapshot=on"]
    result = subprocess.run(cmd, cwd=d, timeout=45)
    (d / "status").write_text(f"{result.returncode}\n")


def expected(case, first, visits):
    """Construct both decoded leaves and their six masked paging entries."""
    direct = [TARGET, 2, 1, 0, 1, 0, 0, 6, 0, first, first + 4096, LEAF]
    second = first if case == "shared" else first + 8192
    other = [HIGH, 2, 1, 0, 1, 0, 0, 6, 0, second, second + 4096, LEAF]
    if case == "direct-ro":
        direct[2] = 0
        direct[11] &= ~2
    elif case == "alternate-ro":
        other[2] = 0
        other[9] &= ~2
    elif case == "direct-nx":
        direct[4] = 0
        direct[11] |= NX
    elif case == "alternate-nx":
        other[4] = 0
        other[10] |= NX
    elif case == "alternate-user":
        other[3] = 1
        for i in (9, 10, 11):
            other[i] |= 4
    elif case.endswith(("-uc", "-same-type")):
        path = direct if case.startswith("direct") else other
        if case.endswith("-uc"):
            path[5], path[7] = 3, 0
            path[11] |= 24
        else:
            path[5] = 4
            path[11] |= 4096
    elif case == "moved":
        other[0] += 1 << 39
        other[9] = 0
    elif case == "repointed":
        other[10] += 4096
    if case in ("lost-direct", "lost-both"):
        direct[:9] = [0] * 9
        direct[11] = 0
    if case in ("lost-alternate", "lost-both"):
        other[:9] = [0] * 9
        other[11] = 0
    extra = int(case == "third")
    identity = int(bool(direct[0]))
    count = identity + int(bool(other[0])) + extra
    # The third alias triggers EXTRA_ALIAS partway through the walk.
    return [12 * extra, visits + 2 * extra, count, identity, 0, 1, 0x88, *direct, *other]


def validate(index, values):
    require(len(values) == 137 and values[-2] == 1, "Missing root restoration or short log")
    require(values[-1] == sum(values[:-1]) % (1 << 64), "Wrong observation sum")
    case = CASES[index]
    before, repeat, after, last = [values[i:i+32] for i in (7, 39, 71, 103)]
    first = before[17]
    require(first & 4095 == 3 and 0x101000 <= first < 0x20000000 - 4*4096, "Bad private arena")
    require(before == repeat and before[1] >= 5, "Unstable baseline")
    require((after == last) == (case != "between"), "Wrong post-exit stability")
    require((after[7] == last[7]) == (case != "between"), "Unexpected fingerprint repeat")
    base = "shared" if case == "shared" else "separate"
    for row, change in ((before, base), (after, case),
                        (last, "alternate-ro" if case == "between" else case)):
        want = expected(change, first, before[1])
        if case == "between" and row is last:
            # This fault changes the high leaf instead of its ancestor.
            want[-3] |= 2
            want[-1] &= ~2
        require(row[:7] + row[8:] == want, f"Wrong {case} path or raw paging entries")
    paired = case in ("shared", "separate", "transient")
    whole = paired and before == after
    require(values[:7] == [index, 1, 1, int(case != "between"), int(paired), int(whole),
                           int(case == "transient")], "Wrong case, notification, CPU state or verdict")
    return paired, whole


def check_log(folder, index):
    d = folder / "cases" / str(index)
    require((d / "status").read_text().strip() == "67", f"{CASES[index]} guest stopped early")
    raw = (d / "log").read_bytes()
    require(re.fullmatch(rb"(?:[0-9a-f]{16} ){137}", raw), "Invalid log")
    words = [int(s, 16) for s in raw.split()]
    result = validate(index, words)
    # Fault each word separately, including the verdict, independently
    # repeated fingerprints, raw entries and restoration receipt.
    for j in range(len(words)):
        corrupt = words.copy()
        corrupt[j] ^= 1
        try:
            validate(index, corrupt)
        except ValueError:
            continue
        raise ValueError(f"Missed {CASES[index]} evidence corruption at word {j}")
    # Also exercise the semantic checks independently of the additive sum.
    for j in range(len(words) - 1):
        corrupt = words.copy()
        if CASES[index] == "between" and j in (78, 110):
            # Substitute the other pass's fingerprint in this unequal pair.
            corrupt[j] = words[110 if j == 78 else 78]
        else:
            corrupt[j] ^= 1
        corrupt[-1] = sum(corrupt[:-1]) % (1 << 64)
        try:
            validate(index, corrupt)
        except ValueError:
            continue
        raise ValueError(f"Missed {CASES[index]} semantic corruption at word {j}")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="fresh output directory or saved evidence")
    parser.add_argument("--replay", action="store_true")
    args = parser.parse_args()
    folder = args.folder.resolve()
    if not args.replay:
        build(folder)
    code = (folder / "pair.efi").read_bytes()
    require(subprocess.check_output(["mtype", "-i", "esp", "::EFI/BOOT/BOOTX64.EFI"],
                                    cwd=folder) == code, "Guest disk image disagrees with binary")
    # Pinned Zig x86-64 codegen: EFI call, test RAX, conditional jump,
    # CLI, direct call. No instrumentation runs inside this gap.
    pattern = rb"\xff\x93\xe8\x00\x00\x00\x48\x85\xc0\x75.\xfa\xe8"
    require(len(re.findall(pattern, code, re.S)) == 1, "Unexpected EFI success path")
    print("EFI", hashlib.sha256(code).hexdigest(), flush=True)
    matched = full_matches = 0
    for i, case in enumerate(CASES):
        if not args.replay:
            run(folder, i)
        paired, whole = check_log(folder, i)
        matched += paired
        full_matches += whole
        print(f"{case}: pair={int(paired)} whole={int(whole)} restored=1 grants=0", flush=True)
    print(f"PASS {len(CASES)} exits, {matched} matching pairs, {full_matches} matching full maps, "
          f"{137*len(CASES)} word faults and {136*len(CASES)} faults with updated checksums rejected")


if __name__ == "__main__":
    main()
