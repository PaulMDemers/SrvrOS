"""Reproduce the Pro status bits only in Q35. No physical boot or device access."""
import argparse
import hashlib
import json
from pathlib import Path
import secrets
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from loader_continuity import LOADER, require, run_guest, vm
from prelimine import fields

BINS = Path("build/tests/pro121-same-boot")
OFF = vm.DISABLED
PRO = vm.FIRMWARE_STATUS
TE = OFF | vm.ENABLE
CASES = (("default", PRO, False), ("keep", PRO, True), ("inactive", OFF, False),
         ("translation", TE, False), ("stale", PRO, False), ("damaged", PRO, False),
         ("missing", PRO, False))


def checksum(words):
    check = 14695981039346656037
    for word in words:
        check = ((check ^ word) * 1099511628211) % (1 << 64)
    return check


def endpoint(q, root, status):
    def read(op, offset):
        return q.command(op, vm.VTD + offset)

    require(read("readl", 28) == status and read("readq", 32) == root, "Unexpected status or RTADDR")
    identity = (read("readl", 0), read("readq", 8), read("readq", 16))
    tables = (vm.verify_root(q, root), vm.table_digest(q, vm.INTERRUPT_ROOT, 1))
    require(read("readl", 28) == status and read("readq", 184) == vm.INTERRUPT_ROOT | 7,
            "Status drift or wrong IRTA")
    return identity, tables


def exercise(q, root, proc, debug, mode, initial, keep, boot, *, boundary=None, loader_line="", corrupt=None):
    edu = q.edu(vm.EDU_SLOT)
    page = root + vm.ARENA_PAGES * vm.PAGE
    data = page + vm.SCRATCH_OFFSET
    slot = page + 2048
    require(q.command("readl", vm.VTD + 28) == 0, "Dirty guest")
    q.command("writeq", vm.VTD + 32, root)
    q.command("write", vm.INTERRUPT_ROOT, vm.PAGE, "0x" + "00" * vm.PAGE)
    q.command("writeq", vm.VTD + 184, vm.INTERRUPT_ROOT | 7)
    q.command("writel", vm.VTD + 24, OFF)
    enable = initial ^ OFF
    if enable:
        q.command("writel", vm.VTD + 24, enable)
    identity, tables = endpoint(q, root, initial)
    vm.check_dma(q, edu, data, initial != OFF)
    vm.check_dma(q, edu, vm.AFTER_GRAPHICS, False)
    fault = mode in ("stale", "damaged", "missing", "loader-refused")
    q.command("writeq", page + 144, boot)
    if not fault:
        q.command("writeb", page + 152, 1)
    if boundary is None:
        q.command("writeb", data + 8, 1)
    else:
        boundary(q, root, boot, identity, data + 8)
    ready = f"pro121-kernel ready boot={boot:016x}\n"
    stop = "pro121-kernel stopped\n"
    text = vm.wait_for_output(debug, lambda s: ready in s or stop in s, proc, 60)
    line = f"pro121-q35-efi stable=2 root=match irta=match gsts={initial:08x}\n"
    require(text.count(line + ready) == 1, "Missing EFI or kernel receipt gate")
    prefix = text[:text.index(ready) + len(ready)]
    words = [0x3130545631323150, boot, vm.VTD, 2, initial, *identity, root, vm.INTERRUPT_ROOT | 7]
    def snapshot():
        return [q.command("readq", slot + 8 * i) for i in range(11)]
    require(snapshot() == words + [checksum(words)], "EFI disagrees with QTest")
    if mode == "stale":
        words[1] ^= 1
        q.command("writeq", slot + 8, words[1])
        q.command("writeq", slot + 80, checksum(words))
    elif mode == "damaged":
        q.command("writeq", slot + 32, OFF)
    elif mode == "missing":
        q.command("write", slot, 88, "0x" + "00" * 88)
    if corrupt:
        corrupt(q, page)
    if fault:
        q.command("writeb", page + 152, 1)
    guest = vm.wait_for_output(debug, lambda s: stop in s, proc, 30)
    final = initial if keep else OFF
    policy = "keep" if keep else "default"
    expected = ("pro121-kernel refused receipt\n" if fault else
                loader_line + f"pro121-kernel policy={policy} boot={boot:016x} before={initial:08x} after={final:08x} "
                f"xor={initial ^ final:08x} passes=2+2 pointers=same grants=0\n")
    require(guest == prefix + expected + stop and guest.count("pro121-q35-efi") == 1 and
            guest.count("pro121-kernel ready") == 1, "Kernel verdict mismatch")
    if not fault:
        require(snapshot() == words + [checksum(words)], "Receipt drift")
    require(endpoint(q, root, final) == (identity, tables), "Identity or table content changed")
    vm.check_dma(q, edu, data, final != OFF)
    vm.check_dma(q, edu, vm.AFTER_GRAPHICS, False)
    return dict(policy=policy, boot=f"{boot:016x}", efi=fields(initial), qtest_after=fields(final),
                kernel=None if fault else fields(final), refused=fault, denied_before=initial != OFF,
                denied_after=final != OFF, allowed_control=True, tables_match=True)


def main():
    if not __debug__:
        sys.exit("QTest helpers require assertions")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    loader = Path("build/limine-binary/BOOTX64.EFI")
    require(hashlib.sha256(loader.read_bytes()).hexdigest() == LOADER, "Wrong Limine release")
    args.output.mkdir()
    records = {}
    for name, initial, keep in CASES:
        folder = args.output / name
        folder.mkdir()
        commands = [OFF] + ([initial ^ OFF] if initial != OFF else [])
        if not keep and initial != OFF:
            if initial == PRO:
                commands.append(vm.INTERRUPT_REMAP)
            commands.append(0)
        boot = secrets.randbits(63) + 1
        def run(q, root, proc, debug):
            return exercise(q, root, proc, debug, name, initial, keep, boot)
        record = run_guest(folder, BINS, keep, loader, True, commands, run, trace_writes=True)
        records[name] = record
        print(name, record, flush=True)
    require(len({r['boot'] for r in records.values()}) == len(CASES), "Reused boot token")
    (args.output / "result.json").write_text(json.dumps(dict(q35=records, loader=LOADER,
        native_grants=0, physical_transition="unknown", continuity_proven=False), indent=2) + "\n")


if __name__ == "__main__":
    main()
