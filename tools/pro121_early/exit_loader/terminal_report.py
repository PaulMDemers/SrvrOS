"""Validate a Pro EFI exit photo transcription through the CRC line."""
import argparse
import json
from pathlib import Path
import re
import zlib


def require(condition, why):
    if not condition:
        raise ValueError(why)


def decode(text, release, *, vm=False):
    rows = [s.rstrip() for s in text.splitlines()]
    require(len(rows) == 8 and all(0 < len(s) <= 62 for s in rows), "Need eight lines")
    require(re.fullmatch(r"[0-9a-f]{16}", release) and int(release, 16), "Invalid release")
    label = "VM ONLY" if vm else "PRO STOP"
    require(rows[0] == f"{label} EXIT MATCH {release}", "Wrong trial or no successful match")
    payload = "".join(s.ljust(62) for s in rows[:7]).encode("ascii")
    require(rows[7] == f"CRC {zlib.crc32(payload):08x}", "Check transcription")
    flags = re.fullmatch(r"RC 00 WALK 00 PAIR 1 WHOLE ([01])", rows[1])
    require(flags, "Refused or incomplete exit")
    whole = flags[1] == "1"
    suffix = "N 01 WP 1 UC 88" if vm else "N 02 WP 1 UC 08"
    tables = re.fullmatch(r"TABLES HEX ([a-f0-9]{4}) TO ([a-f0-9]{4}) " + suffix, rows[2])
    require(tables, "Unexpected mapping count or controls")
    counts = [int(s, 16) for s in tables.groups()]
    require(all(3 <= n <= 2048 for n in counts), "Invalid visit count")
    require(rows[3] == "I 00000000fed91000 L2 WUX 101 IDX 0 MPE 060", "Wrong identity")
    high = "A 0000000000000000 L0 WUX 000 IDX 0 MPE 000" if vm else (
        "A ffff8000fed91000 L2 WUX 101 IDX 0 MPE 060")
    require(rows[4] == high, "Wrong alternate path")
    hashes = re.fullmatch(r"MAP ([a-f0-9]{16}) TO ([a-f0-9]{16})", rows[5])
    require(hashes and whole == (counts[0] == counts[1] and hashes[1] == hashes[2]),
            "Inconsistent whole-map result")
    smi = re.fullmatch(r"SMI ([a-f0-9]{8}) TO ([a-f0-9]{8})", rows[6])
    require(rows[6] == "SMI NA" if vm else smi, "Wrong SMI format")
    return dict(release=release, vm=vm, measured_aliases=1 if vm else 2,
                visits=counts, whole_map_match=whole, fingerprints=hashes.groups(),
                smi_counts=None if vm else [int(x, 16) for x in smi.groups()],
                continuous_protection=False, grants=0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release")
    parser.add_argument("photo", type=Path)
    args = parser.parse_args()
    print(json.dumps(decode(args.photo.read_text(), args.release), indent=2))
