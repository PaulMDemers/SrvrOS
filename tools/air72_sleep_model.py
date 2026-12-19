#!/usr/bin/env python3
"""Run the reference Air AML in the offline namespace probe with private, synthetic devices."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile

PROBE = Path(__file__).resolve().parents[1] / "build/tools/acpi-namespace"
TABLES = ["DSDT", "ECDT", "FACP"] + [f"SSDT{i}" for i in range(1, 9)]
REFERENCE = "5a55b943defae5da08e54fb8af3e24d050108567614c762b60d8a9c90447d7f8"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def run(tables, status, *, missing_gpio=False):
    with tempfile.TemporaryDirectory(prefix="air72-aml-") as name:
        folder = Path(name)
        def model(key, data):
            path = folder / key
            path.write_bytes(data)
            return path

        # GNVS addresses the synthetic IGD operation region. The processor
        # table requires two nonempty I/O declarations. Neither is mapped.
        gnvs = bytearray(0x282)
        struct.pack_into("<I", gnvs, 0x130, 0x10000000)
        gnvs[0x29] = 4 if status & 2 else 1
        pnvs = bytearray(83)
        struct.pack_into("<HHHB", pnvs, 75, 0x3000, 1, 0x3001, 1)
        ec = bytearray(256)
        ec[0x60] = status
        pci = model("pci", bytes(256))
        base = 0xa74 if missing_gpio else 0x800
        gpio = model("gpio", bytes([0xa5]) * (0xc00 - base))
        args = [PROBE, "--initialize", "--darwin", "--ec-contract", tables["ECDT"], tables["FACP"],
                "--ec-model", model("ec", ec), "--io-model", f"{base}:{gpio}",
                "--io-model", f"0x80:{model('post', bytes(4))}",
                "--region", f"0x8ad28a90:{model('gnvs', gnvs)}",
                "--region", f"0x10000000:{model('igdm', bytes(8192))}",
                "--region", f"0x8ad2af90:{model('pnvs', pnvs)}",
                "--region", f"0xfed1c000:{model('rcrb', bytes(16384))}"]
        for device in ("1f.3", "3.0", "1f.0"):
            args.extend(["--pci", f"0:0:{device}:{pci}"])
        args.extend([tables["DSDT"], *(tables[f"SSDT{i}"] for i in range(1, 9)), "--",
                     r"\OSDW", r"\_S3", r"\_TTS:3", r"\SLTP", r"\_PTS:3", r"\_WAK:3",
                     r"\_TTS:0", r"\SLTP", r"\EICM", r"\S3S4"])
        return subprocess.run(args, capture_output=True, text=True, timeout=6)


def verify(result, status):
    log = result.stdout
    require(result.returncode == 0 and "namespace-init: PASS" in log and
            "ec-model: disconnect=PASS" in log and "probe: tables=9 denied=0" in log and
            log.endswith("remaining_allocated=0 errors=0\n"), "Offline namespace refused")
    outcomes = [line for line in log.splitlines() if line.startswith("\\")]
    require(outcomes == [r"\OSDW = 0x1", r"\_S3 = [0x5, 0x5, 0x0]", r"\_TTS:3 = <no return>",
                         r"\SLTP = 0x3", r"\_PTS:3 = <no return>", r"\_WAK:3 = [0x0, 0x0]",
                         r"\_TTS:0 = <no return>", r"\SLTP = 0x0", r"\EICM = 0x1", r"\S3S4 = 0x1"],
            "Unexpected OS selection, sleep type or firmware return")
    # Compare every transition write, including the neighboring GPIO bits.
    transition = log.split("sleep-model: begin=", 1)[1].split("ec-contract:", 1)[0]
    ec = [line for line in transition.splitlines() if line.startswith(("ec-model: read", "ec-model: write"))]
    require(ec == ["ec-model: write address=10 width=8 value=03",
                   "ec-model: write address=10 width=8 value=00"] +
            [f"ec-model: read address=60 width=8 value={status:02x}"] * 3, "Unexpected EC traffic")
    gpio = ["io-model: read port=0x9e4 width=8 before=0xa5 value=0xa5",
            "io-model: write port=0x9e4 width=8 before=0xa5 value=0xa1",
            "io-model: read port=0xa74 width=8 before=0xa5 value=0xa5",
            "io-model: write port=0xa74 width=8 before=0xa5 value=0xa5"]
    io = [line for line in transition.splitlines() if line.startswith("io-model:")]
    require(io == ["io-model: write port=0x80 width=32 before=0x0 value=0x3", *gpio,
                   "io-model: write port=0x80 width=32 before=0x3 value=0x0",
                   *(line.replace("0xa5", "0xa1") for line in gpio[:2]), *gpio[2:]], "Unexpected port traffic")
    writes = [(int(a, 16), int(v, 16)) for a, v in re.findall(
        r"memory-model: write address=0x([0-9a-f]+) width=8 before=\S+ value=0x([0-9a-f]+)", transition)]
    def word(address, value):
        return [(address + offset, byte) for offset, byte in enumerate(value.to_bytes(4, "little"))]
    expected = [entry for value in (0, 3, 0) for entry in word(0x8ad28a9b, value)]
    expected += [(0x8ad28a9f, status & 1), *word(0x100001ac, status & 1), (0x8ad28aa0, status >> 1 & 1)]
    require("pci-model:" not in transition and transition.count("memory-model: write") == len(expected)
            and writes == expected, "Unexpected memory or PCI access")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    tables = {name: args.directory / name for name in TABLES}
    require(hashlib.sha256(b"".join(path.read_bytes() for path in tables.values())).hexdigest() == REFERENCE,
            "Expected the reference Air7,2 firmware capture")
    for status in (0, 1, 2, 3):
        verify(run(tables, status), status)
    refused = run(tables, 3, missing_gpio=True)
    require(refused.returncode == 1 and "namespace-init: PASS" in refused.stdout and
            "SystemIO access denied" in refused.stderr and r"sleep-model: begin=\_PTS:3" in refused.stdout
            and r"sleep-model: begin=\_WAK:3" not in refused.stdout, "Expected refusal at missing GPIO")
    print("air72-aml: PASS four simulated lid/AC combinations and missing GPIO refusal, hardware_access=none")


if __name__ == "__main__":
    main()
