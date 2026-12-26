"""Compare a hash-checked archived Pro kernel observation with disposable EFI controls."""
import argparse
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from loader_boundary import SESSION, verify, require
from post_exit_paths import DMAR, checked


def fields(status):
    return dict(gsts=hex(status), translation=bool(status & (1 << 31)),
                queued_invalidation=bool(status & (1 << 26)),
                interrupt_remapping=bool(status & (1 << 25)))


def historical(run, dmar):
    receipt = verify(run)
    table = checked(dmar, DMAR)
    fingerprint = 14695981039346656037
    for byte in table:
        fingerprint = ((fingerprint ^ byte) * 1099511628211) % (1 << 64)
    require(len(table) == 136 and sum(table) % 256 == 0 and fingerprint == 0x722775ad66626863 and
            int.from_bytes(table[80:88], "little") == 0xfed91000, "Unexpected shared remapper")
    log = (run / "evidence" / SESSION / "boot.log").read_text()
    samples = [s for s in log.splitlines() if s.startswith("bcm43602-dma: sample=")]
    require(samples == [f"bcm43602-dma: sample={i} gsts=0x0000000041000000 translation=0 root_present=1"
                        for i in range(2)], "Requalify historical fields")
    return dict(release=receipt["release"], session=SESSION, samples=2, root_present=True,
                **fields(0x41000000), pre_loader=None, root_identity=None, irta=None)


def trace_check(text, mode):
    # Separate the guest's dword reads from QTest's two setup checks
    # (which end with an eight-byte IRTA read) and Limine's subsequent reads.
    operations = text.splitlines()
    boundary = "vtd_reg_read addr 0xb8 size 0x8"
    ends = [i for i, line in enumerate(operations) if line == boundary]
    require(len(ends) == 3, "Missing QTest brackets")
    offsets = [28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28] * 2
    sequence = [f"vtd_reg_read addr {offset:#x} size 0x4" for offset in offsets]
    start = ends[1] + 1
    require(operations[start:start + len(sequence)] == sequence and start + len(sequence) < ends[2],
            "Unexpected pre-Limine access sequence")
    tail = ["vtd_reg_read addr 0x1c size 0x4", "vtd_reg_read addr 0x20 size 0x8",
            "vtd_reg_read addr 0x1c size 0x4", boundary]
    loader = [] if mode == "keep" else ["vtd_reg_read addr 0x1c size 0x4"]
    if mode == "on":
        loader += ["vtd_reg_write_gcmd status 0xc1000000 value 0x0", "vtd_reg_read addr 0x1c size 0x4"]
    require(operations[start + len(sequence):] == loader + tail, "Unexpected post-sample operations")
    return len(sequence)


def compare(run, dmar, fixture):
    baseline = historical(run, dmar)
    records = json.loads((fixture / "result.json").read_text())
    require(records["native_grants"] == 0, "Unexpected grant")
    output = {}
    for mode, before, after in (("off", 0x41000000, 0x41000000), ("on", 0xc1000000, 0x41000000),
                                ("keep", 0xc1000000, 0xc1000000)):
        case = records["q35"][mode]
        first, last = case["before"], case["after"]
        require(first["guest_efi"] == first["gsts"] == hex(before) and last["gsts"] == hex(after)
                and first["root"] == last["root"] and first["digest"] == last["digest"],
                "Inconsistent Q35 evidence")
        trace = (fixture / mode / "trace").read_text()
        debug = (fixture / mode / "debug").read_text()
        require(re.findall(r"^pro121-q35-efi .*$", debug, re.M) ==
                [f"pro121-q35-efi stable=2 root=match irta=match gsts={before:08x}"],
                "Missing guest observation")
        output[mode] = dict(efi=fields(before), kernel_phase=fields(after), reads=trace_check(trace, mode),
                            same_status_as_archived_kernel=last["gsts"] == baseline["gsts"])
    return dict(archived_kernel=baseline, q35_only=output, physical_transition="unknown",
                continuity_proven=False, grants=0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("archive", "dmar", "fixture"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    print(json.dumps(compare(args.archive, args.dmar, args.fixture), indent=2))
