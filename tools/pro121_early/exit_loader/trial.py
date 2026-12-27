"""Disposable Q35 only. Compare source-built Limine with the independent paused CPU sample."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "same_boot"))
from exit_probe import CASES, OFF, PRO, IR, capture
from run import exercise, fields, require, run_guest, vm, checksum

BINS = Path("build/tests/pro121-source-loader")
SCRATCH = 0x8b800000
TAG = 0x3154495845353351
FAULTS = ("unarmed", "occupied", "scratch", "corrupt", "stale", "identity")


def layout_for(loader):
    # Only accept a GCC build with this exit loop and a direct call to the probe.
    elf = loader.parents[1] / "common-uefi-x86-64/limine.elf"
    symbols = subprocess.check_output(["nm", str(elf)], text=True)
    probe, = re.findall(r"^([0-9a-f]+) t q35_after_exit$", symbols, re.M)
    sampler, = re.findall(r"^([0-9a-f]+) t sample_once(?:\.constprop\.\d+)?$", symbols, re.M)
    code = loader.read_bytes()
    pattern = bytes.fromhex("ff90e80000004883c4204885c075")
    require(code.count(pattern) == 1, "Unrecognized exit site")
    site = code.index(pattern)
    success = site + len(pattern) + 1
    start = success + 5
    returned = start + 5
    require(code[success: start+1] == bytes.fromhex("fa488d7b01e8") and
            returned + int.from_bytes(code[start+1:returned], "little", signed=True) == int(probe, 16),
            "Unverified observation point")
    return dict(sampler=int(sampler, 16), call=site, success=success, probe=int(probe, 16), returned=returned,
                site=code[site:returned].hex(), digest=hashlib.sha256(code).hexdigest())


def receipt(q, page):
    return [q.command("readq", page + 2160 + i*8) for i in range(12)]


def run_case(folder, loader, layout, name):
    layout = dict(layout, restore=name == "identity", mapped=name not in ("unarmed", "scratch", "occupied"))
    initial, changes, keep = CASES.get(name, CASES["loader"])
    folder.mkdir()
    token = secrets.randbits(63) + 1
    attempts = 2 if name == "retry" else 1
    middle = OFF | changes[-1] if changes else initial
    expected = [OFF] + ([initial ^ OFF] if initial != OFF else []) + list(changes)
    if not keep and middle != OFF:
        expected += ([IR] if middle == PRO else []) + [0]

    def inject(q, page):
        if name == "unarmed":
            q.command("writeq", page + 2152, 0)
        elif name == "occupied":
            q.command("writeq", page + 2160, 1)
        elif name == "scratch":
            q.command("writeq", SCRATCH + 4096, 1)
        elif name == "identity":
            # Change a capability in the synthetic observation, not the remapper.
            # Recompute the checksum so the mismatch is found inside the mapping.
            slot = page + 2048
            first = [q.command("readq", slot + 8*i) for i in range(11)]
            changed = first[:]
            changed[6] ^= 1
            q.command("writeq", slot + 48, changed[6])
            q.command("writeq", slot + 80, checksum(changed[:-1]))

            def restore():
                require(not any(receipt(q, page)), "Unexpected publication on mismatch")
                q.command("writeq", slot + 48, first[6])
                q.command("writeq", slot + 80, first[10])
            return restore

    def guest(q, root, proc, debug, tmp=None):
        page = root + vm.ARENA_PAGES * vm.PAGE
        reading = {}

        def boundary(*args):
            reading.update(capture(tmp, folder, *args, changes, layout=layout, inject=inject))
            require(reading["exit"] == fields(middle), "Wrong external sample")

        def corrupt(q, page):
            if name == "corrupt":
                q.command("writeq", page + 2160 + 40, OFF)
            if name == "stale":
                row = receipt(q, page)
                row[1] ^= 1
                q.command("writeq", page + 2160 + 8, row[1])
                q.command("writeq", page + 2160 + 88, checksum(row[:-1]))

        line = f"pro121-loader gsts={middle:08x} attempts={attempts:02x}\n"
        case = "loader-refused" if name in FAULTS else "exit"
        result = exercise(q, root, proc, debug, case, initial, keep, token,
                          boundary=boundary if tmp else None,
                          loader_line=line, corrupt=corrupt)
        row = receipt(q, page)
        expected_scratch = bytearray(4 * vm.PAGE)
        if name == "scratch":
            expected_scratch[vm.PAGE] = 1
        require(q.command("read", SCRATCH, len(expected_scratch)) == int.from_bytes(expected_scratch, "big"),
                "Temporary mapping pages not restored")
        return dict(result, **reading, receipt=row)
    return run_guest(folder, BINS, keep, loader, True, expected, guest, trace_writes=True, exit_probe=name != "independent")


def main():
    require(__debug__, "Enable assertions")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("cases", nargs="*")
    args = parser.parse_args()
    loader = args.build / "obj/bin/BOOTX64.EFI"
    layout = layout_for(loader)
    args.output.mkdir()
    (args.output / "layout.json").write_text(json.dumps(layout, indent=2))
    for name in args.cases or [*CASES, *FAULTS, "independent"]:
        require(name in CASES or name in FAULTS or name == "independent", "Unknown case")
        folder = args.output / name
        row = run_case(folder, loader, layout, name)
        (folder / "row.json").write_text(json.dumps(row, indent=2))
        print(name, hex(row["receipt"][5]), "refused" if row["refused"] else "accepted", flush=True)


if __name__ == "__main__":
    main()
