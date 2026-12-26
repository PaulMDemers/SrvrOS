"""Replay pinned, local STA request archives through the supervised host fixture."""

import argparse
import hashlib
from pathlib import Path
import subprocess


# Pin the original inputs, including delimiters, read replies and receipts.
# No capture, private driver or device is needed by the portable C tests.
READINESS = "7a644d5d8ec2932359375f9876dd82ce0decfa79203336e78d3618a95a29ef66"
CLOCK = "d4c99fb4b0561098a8749bf6e992df27d4da32c9ebf58f05896b63b728ec6c02"
RESOURCE = "cd2e896b997855464c13a2c676a989aea8ba1c309e0d32f67f11063859892fd2"


def stream(lines, readiness, erom=None):
    core, wrapper = 0x18001000, 0x18101000
    bars = writes = reads = 0
    events = []
    rom_reads = []
    for line in lines:
        kind, phase, number, index, *data = line.split()
        stage, number, index = map(int, (phase, number, index))
        pci = kind in ("PCI", "CFG")
        if pci:
            write = kind == "CFG"
            offset, value = (int(x, 16) for x in data)
            width = 4
            writes += write
            reads += not write
            if number != bars or index != (writes if write else reads):
                raise ValueError("PCI request out of order")
            if stage == 0:
                # session() already reads the initial primary selector.
                if events or write or offset != 0x80 or value != core:
                    raise ValueError("unexpected initial PCI read")
                continue
        elif kind == "BAR":
            primary, secondary, op, addr, word = data
            offset, value = int(addr, 16), int(word, 16)
            bars += 1
            if (number, index, int(primary, 16), int(secondary, 16)) != (
                    bars, writes, core, wrapper):
                raise ValueError("BAR request out of order or wrong window")
            if op not in ("R2", "W2", "R4", "W4"):
                raise ValueError("bad BAR operation")
            width, write = int(op[1]), op[0] == "W"
            if erom is not None and core == 0x1810a000:
                # The original logger redacts EROM reads. Supply only the
                # separately verified words to the private host process.
                if op != "R4" or value or offset % 4 or not 0 <= offset < 304:
                    raise ValueError("unexpected EROM request")
                rom_reads.append(offset // 4)
                value = erom[offset // 4]
        else:
            raise ValueError("unknown request")
        events.append(f"{stage} {int(pci)} {core:x} {wrapper:x} "
                      f"{offset:x} {width} {int(write)} {value:x}\n")
        if pci and write:
            if offset == 0x80:
                core = value
            elif offset in (0xac, 0x70):
                wrapper = value
    if erom is not None and (len(rom_reads) != 87 or set(rom_reads) != set(range(76))):
        raise ValueError("incomplete EROM access sequence")
    expected = (820, 131, 0) if readiness else (805, 131, 34)
    if (bars, writes, reads) != expected:
        raise ValueError("incomplete request record")
    return len(events), "".join(events).encode("ascii")


def archive(path, erom=None):
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if digest not in (READINESS, CLOCK, RESOURCE):
        raise ValueError(f"{path.name} is not a pinned STA replay")
    lines = raw.decode("ascii").splitlines()
    if digest == READINESS:
        if erom is not None:
            raise ValueError("startup requires a trace with read replies")
        starts = [i + 1 for i, s in enumerate(lines) if s == "BEGIN"]
        ends = [i for i, s in enumerate(lines) if s.startswith("END ")]
        return [stream(lines[a:b], True) for a, b in zip(starts, ends, strict=True)]
    end = next(i for i, s in enumerate(lines) if s.startswith("PASS "))
    return [stream(lines[:end], False, erom)]


def replay(fixture, count, payload, index):
    header = f"{count} {index}\n".encode("ascii")
    result = subprocess.run([fixture, "live-watch-sta-recorded"], input=header + payload,
                            timeout=10, check=False)
    if result.returncode:
        raise SystemExit(f"STA replay failed at cut {index} of {count}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("records", type=Path, nargs="+")
    parser.add_argument("--fixture", type=Path, default=Path("build/tests/pro112-rx"))
    parser.add_argument("--cuts", action="store_true", help="change each request in isolation")
    args = parser.parse_args()
    try:
        runs = [run for path in args.records for run in archive(path)]
    except (OSError, ValueError) as error:
        parser.error(str(error))
    fixture = args.fixture.resolve()
    seen = set()
    cuts = 0
    for count, payload in runs:
        replay(fixture, count, payload, 0)
        if args.cuts and payload not in seen:
            for index in range(1, count + 1):
                replay(fixture, count, payload, index)
                cuts += 1
        seen.add(payload)
    print(f"PASS {len(runs)} STA sessions, {len(seen)} distinct streams, {cuts} rejected mutations")


if __name__ == "__main__":
    main()
