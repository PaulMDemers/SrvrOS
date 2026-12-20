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


def run(tables, status, *, missing_gpio=False, pads=(0xa5, 0xa5), inherited=0, lid=False, reader=None, policy=False):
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
        ec[0x10] = inherited
        ec[0x60] = status
        if lid:
            ec[0x68] = 0xa4  # Preserve neighboring bits across _PSW.
        pci = model("pci", bytes(256))
        base = 0xa74 if missing_gpio else 0x800
        data = bytearray([0xa5]) * (0xc00 - base)
        if not missing_gpio:
            data[0x9e4 - base], data[0xa74 - base] = pads
        gpio = model("gpio", data)
        args = [PROBE, "--initialize", "--darwin", "--ec-contract", tables["ECDT"], tables["FACP"],
                "--ec-model", model("ec", ec), "--io-model", f"{base}:{gpio}",
                "--io-model", f"0x80:{model('post', bytes(4))}",
                "--region", f"0x8ad28a90:{model('gnvs', gnvs)}",
                "--region", f"0x10000000:{model('igdm', bytes(8192))}",
                "--region", f"0x8ad2af90:{model('pnvs', pnvs)}",
                "--region", f"0xfed1c000:{model('rcrb', bytes(16384))}"]
        for device in ("1f.3", "3.0", "1f.0"):
            args.extend(["--pci", f"0:0:{device}:{pci}"])
        if reader is not None:
            cfg, mmio = bytearray(256), bytearray(0x9000)
            struct.pack_into("<IHH", cfg, 0, 0x9cb18086, 2, 0)
            struct.pack_into("<Q", cfg, 16, 0xc1600000)
            for i, state in enumerate((0x1203, 0x1203, reader, 0x1203)):
                struct.pack_into("<I", mmio, 0x530 + 16*i, state)
            config = model("xhci", cfg)
            args.extend(["--pci", f"0:0:14.0:{config}", "--region", f"0xe00a0000:{config}",
                         "--region", f"0xc1600000:{model('registers', mmio)}"])
        if policy:
            # Match the restricted kernel probe. No EC or global _INI.
            args = [PROBE, "--darwin", "--pci", f"0:0:1f.3:{pci}",
                    "--region", f"0x8ad28a90:{folder/'gnvs'}", "--region", f"0x8ad2af90:{folder/'pnvs'}"]
        args.extend([tables["DSDT"], *(tables[f"SSDT{i}"] for i in range(1, 9)), "--"])
        if policy:
            args.append(r"\PINI")
        args.append(r"\OSDW")
        if policy:
            args.extend([r"\_S3", r"\_SB.LID0._PRW", r"\_SB.PCI0.XHC1._PRW"])
        elif reader is not None:
            args.extend([r"\_SB.PCI0.XHC1._PRW", r"\_SB.PCI0.XHC1._PS3", r"\_SB.PCI0.XHC1._PS0"])
        elif lid:
            args.extend([r"\_SB.LID0._PRW", r"\_SB.LID0._PSW:1", r"\_SB.PCI0.LPCB.EC._Q20",
                         r"\_SB.LID0._LID", r"\_SB.LID0._PSW:0"])
        else:
            args.extend([r"\_S3", r"\_TTS:3", r"\SLTP", r"\_PTS:3", r"\_WAK:3",
                         r"\_TTS:0", r"\SLTP", r"\EICM", r"\S3S4"])
        return subprocess.run(args, capture_output=True, text=True, timeout=6)


def verify(result, status, pads=(0xa5, 0xa5)):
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
    def update(port, old, new):
        return [f"io-model: read port={port:#x} width=8 before={old:#x} value={old:#x}",
                f"io-model: write port={port:#x} width=8 before={old:#x} value={new:#x}"]
    a, b = pads
    # The Darwin _SB._INI sets GN46 before _PTS. Check the complete
    # initialization I/O trace separately so a firmware change cannot
    # silently turn a read-only snapshot into a different starting state.
    init = log.split("sleep-model: begin=", 1)[0]
    # The reference EC._REG(3,1) establishes the awake state before
    # sampling lid/AC. Check the sequence separately from _PTS and _WAK.
    require([line for line in init.splitlines() if line.startswith("ec-model:")] ==
            ["ec-model: write address=10 width=8 value=00",
             *[f"ec-model: read address=60 width=8 value={status:02x}"] * 3,
             r"ec-model: notify path=\_SB_.ADP1 value=80",
             "ec-model: connect=PASS api=0 errors=0 warnings=0 denied=0 hardware_access=none"],
            "Unexpected EC connection traffic")
    require([line for line in init.splitlines() if line.startswith("io-model:")] ==
            [*update(0xa74, b, b | 4), *update(0xb90, 0xa5, 0xad)], "Unexpected initialization GPIO access")
    b |= 4
    io = [line for line in transition.splitlines() if line.startswith("io-model:")]
    require(io == ["io-model: write port=0x80 width=32 before=0x0 value=0x3",
                   *update(0x9e4, a, a & ~4), *update(0xa74, b, b | 4),
                   "io-model: write port=0x80 width=32 before=0x3 value=0x0",
                   *update(0x9e4, a & ~4, a & ~4), *update(0xa74, b | 4, b | 4)], "Unexpected port traffic")
    writes = [(int(a, 16), int(v, 16)) for a, v in re.findall(
        r"memory-model: write address=0x([0-9a-f]+) width=8 before=\S+ value=0x([0-9a-f]+)", transition)]
    def word(address, value):
        return [(address + offset, byte) for offset, byte in enumerate(value.to_bytes(4, "little"))]
    expected = [entry for value in (0, 3, 0) for entry in word(0x8ad28a9b, value)]
    expected += [(0x8ad28a9f, status & 1), *word(0x100001ac, status & 1), (0x8ad28aa0, status >> 1 & 1)]
    require("pci-model:" not in transition and transition.count("memory-model: write") == len(expected)
            and writes == expected, "Unexpected memory or PCI access")


def verify_lid(result, status):
    """Exercise the captured lid methods without assuming which EC query was pending on hardware."""
    log = result.stdout
    require(result.returncode == 0 and "ec-model: connect=PASS" in log and
            "ec-model: disconnect=PASS" in log and "probe: tables=9 denied=0" in log and
            log.endswith("remaining_allocated=0 errors=0\n"), "Offline lid evaluation refused")
    opened = status & 1
    require([line for line in log.splitlines() if line.startswith("\\")] == [
        r"\OSDW = 0x1", r"\_SB.LID0._PRW = [0x70, 0x4]", r"\_SB.LID0._PSW:1 = <no return>",
        r"\_SB.PCI0.LPCB.EC._Q20 = <no return>", rf"\_SB.LID0._LID = {opened:#x}",
        r"\_SB.LID0._PSW:0 = <no return>"], "Unexpected wake route or lid state")
    trace = log.split(r"\OSDW = 0x1", 1)[1].split("ec-contract:", 1)[0]
    reads = [f"ec-model: read address=60 width=8 value={status:02x}"] * 2
    require([line for line in trace.splitlines() if line.startswith("ec-model:")] == [
        "ec-model: read address=68 width=8 value=a4", "ec-model: write address=68 width=8 value=a5",
        *reads, r"ec-model: notify path=\_SB_.LID0 value=80", *reads,
        "ec-model: read address=68 width=8 value=a5", "ec-model: write address=68 width=8 value=a4"],
        "Unexpected lid query, notification or wake switch update")
    writes = [(int(a, 16), int(v, 16)) for a, v in re.findall(
        r"memory-model: write address=0x([0-9a-f]+) width=8 before=\S+ value=0x([0-9a-f]+)", trace)]
    mirrors = [(0x8ad28a9f, opened), (0x100001ac, opened), (0x100001ad, 0),
               (0x100001ae, 0), (0x100001af, 0)]
    require(writes == mirrors * 2 and trace.count("memory-model: write") == len(writes) and
            "pci-model:" not in trace and "io-model:" not in trace, "Unexpected lid register effects")


def verify_xhci(tables):
    policy = run(tables, 3, policy=True)
    expected = [r"\PINI = <no return>", r"\OSDW = 0x1", r"\_S3 = [0x5, 0x5, 0x0]",
                r"\_SB.LID0._PRW = [0x70, 0x4]", r"\_SB.PCI0.XHC1._PRW = [0x6d, 0x3]"]
    require(policy.returncode == 0 and [s for s in policy.stdout.splitlines() if s.startswith("\\")] == expected
            and policy.stdout.endswith("probe: tables=9 denied=0 snapshot_writes=4 remaining_allocated=0 errors=0\n"),
            "Private Darwin selection or wake declaration mismatch")
    for state in (0x1203, 0x202e0, 0x2202e0, 0x2a0, 0x202a0):
        result = run(tables, 3, reader=state)
        log = result.stdout
        require("namespace-init: PASS" in log and r"\_SB.PCI0.XHC1._PS3 = <no return>" in log, "Bad XHC1 preparation")
        writes = re.findall(r"^memory-model: write address=(0xc1600[0-9a-f]{3}) .*?value=(0x[0-9a-f]+)$", log, re.M)
        resets = [("0xc1600550", "0x800002a0"), ("0xc1600550", "0x80fe02a0")]
        require(writes == (resets if state == 0x2a0 else []), "Unexpected XHC1 write or warm reset target")
        finished = r"\_SB.PCI0.XHC1._PS0 = <no return>" in log
        if state in (0x202e0, 0x2202e0):
            require(result.returncode == 2 and not finished and
                    "memory/PCI snapshot access budget exceeded" in result.stderr and
                    log.count("memory-model: read address=0xc1600550") > 100, "Polling did not hit the guard")
        else:
            require(result.returncode == 0 and finished and "remaining_allocated=0 errors=0" in log, "XHC1 resume failed")
    print("air72-xhci-aml: PASS private Darwin, wake packages, Polling guard and selective warm reset, hardware_access=none")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--kernel-replay", action="store_true", help="also test the Linux host build of the native Air interpreter")
    parser.add_argument("--vector-log", type=Path, help="repeat with GPIO bytes from a verified awake Air run")
    args = parser.parse_args()
    tables = {name: args.directory / name for name in TABLES}
    require(hashlib.sha256(b"".join(path.read_bytes() for path in tables.values())).hexdigest() == REFERENCE,
            "Expected the reference Air7,2 firmware capture")
    if args.kernel_replay:
        host = PROBE.parents[1] / "tests/air72-aml-host"
        for fault in range(3):
            trial = subprocess.run([host, args.directory, str(fault)], capture_output=True, text=True, timeout=15)
            require(trial.returncode == 0 and trial.stdout.strip() == "air72-aml-host: PASS",
                    f"Native replay case {fault} failed. {trial.stderr[-500:]}")
        print("air72-kernel-aml: PASS private S3 methods, missing IGDM and skipped delay, hardware_access=none")
    verify_xhci(tables)
    for status in (0, 1, 2, 3):
        verify(run(tables, status), status)
        verify_lid(run(tables, status, lid=True), status)
    print("air72-aml-lid: PASS wake switch, query, notification and lid mirrors, hardware_access=none")
    verify(run(tables, 3, inherited=5), 3)
    # Exercise both GPIO transitions even when the default fixture
    # already has the intended output value on one of these pins.
    for pads in ((0x04, 0), (0xfb, 0xff)):
        verify(run(tables, 3, pads=pads), 3, pads)
    if args.vector_log:
        from air72_power import verify_s3_inventory
        log = args.vector_log.read_text(errors="replace")
        sample = verify_s3_inventory(log, vector=True, controller_trial="air72-controller:" in log,
                                     return_trial="s3-dispatch:" in log, lid="air72-lid:" in log, route="air72-route:" in log,
                                     wake="air72-sources:" in log, peers="air72-peers:" in log, reset=any(
            line.startswith("xhci-reset:") for line in log.splitlines()))
        gpio = sample["gpio"]
        require(gpio["stable"], "No stable GPIO sample for replay")
        pads = gpio["pad28"], gpio["pad46"]
        verify(run(tables, 3, pads=pads, inherited=sample.get("ecss_initial", 0)), 3, pads)
        print(f"air72-aml: captured GPIO replay passed, changed28={int(bool(pads[0]&4))} "
              f"init_changed46={int(not (pads[1] & 4))} hardware_access=none")
    refused = run(tables, 3, missing_gpio=True)
    require(refused.returncode == 1 and "namespace-init: PASS" in refused.stdout and
            "SystemIO access denied" in refused.stderr and r"sleep-model: begin=\_PTS:3" in refused.stdout
            and r"sleep-model: begin=\_WAK:3" not in refused.stdout, "Expected refusal at missing GPIO")
    print("air72-aml: PASS four simulated lid/AC combinations and missing GPIO refusal, hardware_access=none")


if __name__ == "__main__":
    main()
