"""Check full Q35 access ordering, including both guests' reads and Limine's writes."""
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import CASES, LOADER, OFF, PRO, fields, require, vm


def read(offset, width=4):
    return f"vtd_reg_read addr {offset:#x} size {width:#x}"


def command(old, value):
    return [f"vtd_reg_write addr 0x18 size 0x4 value {value:#x}",
            f"vtd_reg_write_gcmd status {old:#x} value {value:#x}"]


def expected_trace(root, initial, keep, refused):
    sequence = [read(28), f"vtd_reg_write addr 0x20 size 0x8 value {root:#x}",
                "vtd_reg_write addr 0xb8 size 0x8 value 0x8afa7007",
                *command(0, OFF), f"vtd_reg_dmar_root addr {root:#x} scalable 0"]
    if initial != OFF:
        sequence += command(OFF, initial ^ OFF)
    host = [read(28), read(32, 8), read(0), read(8, 8), read(16, 8), read(28), read(184, 8)]
    pair = [read(i) for i in (28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28)] * 2
    sequence += host + pair
    if not keep:
        sequence.append(read(28))
        if initial == PRO:
            sequence += command(PRO, vm.INTERRUPT_REMAP) + [read(28)]
        if initial != OFF:
            sequence += command(0x43000000 if initial == PRO else initial, 0) + [read(28)]
    return sequence + ([] if refused else pair) + host


def verify(folder):
    summary = json.loads((folder / "result.json").read_text())
    require(summary["loader"] == LOADER and summary["native_grants"] == 0 and
            summary["physical_transition"] == "unknown" and summary["continuity_proven"] is False,
            "Wrong loader or scope")
    records = summary["q35"]
    require(set(records) == {mode for mode, _, _ in CASES}, "Missing or extra case")
    tokens, kernels = set(), {}
    for mode, initial, keep in CASES:
        case = folder / mode
        payload = case / "payload"
        require(hashlib.sha256((payload / "loader/BOOTX64.EFI").read_bytes()).hexdigest() == LOADER,
                "Loader changed")
        kernel = hashlib.sha256((payload / "srvros.elf").read_bytes()).hexdigest()
        require(kernels.setdefault(keep, kernel) == kernel, "Mismatched kernel")
        record = records[mode]
        token = record["boot"]
        require(re.fullmatch("[0-9a-f]{16}", token) and int(token, 16) and token not in tokens, "Wrong boot")
        tokens.add(token)
        refused = mode in ("missing", "stale", "damaged")
        final = initial if keep else OFF
        policy = "keep" if keep else "default"
        require(record["policy"] == policy and record["efi"] == fields(initial) and
                record["qtest_after"] == fields(final) and record["refused"] is refused and
                record["kernel"] == (None if refused else fields(final)) and
                record["denied_before"] is (initial != OFF) and record["denied_after"] is (final != OFF)
                and record["allowed_control"] is True and record["tables_match"] is True, "Bad endpoint")
        lines = (case / "debug").read_text().splitlines()
        roots = [int(s.split("=")[1], 16) for s in lines if s.startswith("srvr-iommu-efi root=")]
        require(len(roots) == 1 and lines.count("srvr-iommu-efi entered") == 1, "Ambiguous EFI boot")
        verdict = ("pro121-kernel refused receipt" if refused else
                   f"pro121-kernel policy={policy} boot={token} before={initial:08x} after={final:08x} "
                   f"xor={initial ^ final:08x} passes=2+2 pointers=same grants=0")
        require([s for s in lines if s.startswith("pro121-")] == [
            f"pro121-q35-efi stable=2 root=match irta=match gsts={initial:08x}",
            f"pro121-kernel ready boot={token}", verdict, "pro121-kernel stopped"], "Mixed guest evidence")
        trace = (case / "trace").read_text().splitlines()
        require(trace == expected_trace(roots[0], initial, keep, refused), f"Wrong VT-d sequence in {mode}")
        require(record["commands"] == [s.split()[-1] for s in trace if s.startswith("vtd_reg_write_gcmd ")],
                "Command mismatch")
        print(mode, "EFI reads=30", "kernel reads=0 (refused)" if refused else "kernel reads=30",
              f"GSTS {initial:08x} -> {final:08x} (QTest)")
    require(kernels[True] != kernels[False], "Missing policy control")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
