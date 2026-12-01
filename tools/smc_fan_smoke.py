#!/usr/bin/env python3
"""Verify the reversible two-fan SMC trial in a disposable QEMU guest."""

import argparse
from functools import partial
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

from displayd_resolution_smoke import build_iso
from lower_device_smoke import run_guest
from smc_als_smoke import (
    DONE, FAN_ACTIVE, FAN_FAULT, PENDING, PROBE,
    read_als, read_fan, read_ticks, smc_vm_guest, wait_for,
)


CASES = ("auto-mode", "lost-ack", "failed-restore", "bad-metadata", "manual-mode")
STATUS = re.compile(rb"^smc-fan-trial: (state=[^\r\n]+)\r?$", re.M)
MODEL = re.compile(rb"smc-fan-vm: ([^\r\n]+)\r?$", re.M)
IDLE, IN_PROGRESS, COMPLETE, LOCKED = range(4)
TRIAL_REFUSED, RESTORED, RESTORED_AFTER_ERROR, UNCERTAIN = range(4)
NOT_ADMITTED = b"smc-fan-trial: unavailable or busy"
MODE, TARGET, MINIMUM, MAXIMUM, SIBLING = "FS! ", "F0Tg", "F0Mn", "F0Mx", "F1Tg"
ORIGINAL, TRIAL, SIBLING_TARGET = 4000, 5000, 6000
LOW, HIGH = 2000, 8000


def fields(line):
    return {key.decode(): int(value) if value.isdigit() else value.decode()
            for key, value in (word.split(b"=", 1) for word in line.split())}


def model_trace(log):
    rows = [fields(line) for line in MODEL.findall(log)]
    assert len(rows) == log.count(b"smc-fan-vm: "), rows
    return rows


def wire_key(row):
    return bytes(row[f"key{i}"] for i in range(4)).decode()


def read_trial(command):
    body = command(b"smc-fan-trial")
    match = STATUS.search(body)
    assert match, body
    return fields(match[1])


def run_trial(command, target):
    body = command(f"smc-fan-trial 0 {target}".encode())
    assert b"smc-fan-trial: queued" in body, body
    return wait_for(partial(read_trial, command), lambda s: s["state"] != IN_PROGRESS, f"fan trial target {target}")


def sibling_target(command):
    assert b"smc-probe: queued" in command(b"smc-probe fan-target 1")

    def probe():
        body = command(b"smc-probe")
        match = PROBE.search(body)
        assert match, body
        kind, state, fan, length, error = (int(match[i], 0) for i in range(1, 6))
        assert (kind, fan, error) == (4, 1, 0), body
        if state == PENDING:
            return None
        assert (state, length) == (DONE, 2), body
        values = match[6].split(b" data=", 1)[1].split()
        assert len(values) == 2, body
        high, low = (int(value, 0) for value in values)
        return (high << 8) | low

    value = wait_for(probe, lambda sample: sample is not None, "second fan target readback")
    assert value == SIBLING_TARGET, value
    return value


def original_reads(mode):
    return [(MODE, mode), (TARGET, ORIGINAL), (MINIMUM, LOW), (MAXIMUM, HIGH)]


def verify_trial_wire(scenario, trace, result):
    mode = 3 if scenario == 4 else 2
    reads = [(wire_key(row), row["value"]) for row in trace if row["phase"] == "read-value"]
    payloads = [row for row in trace if row["phase"] == "write-payload"]
    writes = [(wire_key(row), row["value"]) for row in payloads]
    assert len(reads) == result["reads"] and len(writes) == result["writes"], trace
    assert all(row.get("target1", SIBLING_TARGET) == SIBLING_TARGET for row in trace), trace
    assert all(row.get("mode", mode) & ~1 == mode & ~1 for row in trace), trace
    phases = [row["phase"] for row in trace]
    if scenario == 3:
        assert phases == ["metadata", "metadata"] and not reads and not writes, trace
        return

    assert phases[:4] == ["metadata"] * 4, trace
    initial = original_reads(mode) + [(MODE, mode)]
    trial_reads = [] if scenario == 1 else [(TARGET, TRIAL), (MODE, 3)]
    ending = [] if scenario == 2 else [(TARGET, ORIGINAL), (MODE, mode)]
    assert reads == initial + trial_reads + [(MODE, 3)] + ending, reads
    restore = [(TARGET, ORIGINAL), (MODE, mode)] if mode & 1 else [(MODE, mode), (TARGET, ORIGINAL)]
    expected = [(TARGET, TRIAL), (MODE, 3)] + (restore[:1] if scenario == 2 else restore)
    assert writes == expected, writes

    # Match each command to its exact key, length, big-endian payload and completion.
    starts = [i for i, phase in enumerate(phases) if phase == "write-command"]
    assert len(starts) == len(expected), trace
    for ordinal, (index, (key, value)) in enumerate(zip(starts, expected), 1):
        command, wire, length, payload, ack = trace[index:index + 5]
        assert phases[index:index + 4] == ["write-command", "write-key", "write-length", "write-payload"], trace
        assert command["writes"] == wire["ordinal"] == length["ordinal"] == payload["ordinal"] == ordinal
        assert wire_key(wire) == wire_key(payload) == key
        assert length["length"] == payload["length"] == 2 and payload["command"] == 0x11
        assert bytes((payload["byte0"], payload["byte1"])) == value.to_bytes(2, "big")
        lost = scenario == 1 and ordinal == 2
        failed = scenario == 2 and ordinal == 3
        assert payload["applied"] == (not failed)
        assert ack["phase"] == ("first-ack-held" if lost else "restore-ack-held" if failed else "write-complete")
        if lost:
            assert phases[index + 5:index + 7] == ["idle-after-lost-ack", "read-value"], trace
            recovery = trace[index + 6]
            assert (wire_key(recovery), recovery["value"], recovery["target0"]) == (MODE, 3, TRIAL), recovery
        if failed:
            assert phases[-1] == "restore-ack-held" and (ack["mode"], ack["target0"]) == (3, TRIAL), trace
    counters = {(row["fan_reads"], row["als_reads"]) for row in trace if "fan_reads" in row}
    assert len(counters) == 1, "Ordinary telemetry interleaved with the fan trial"
    if ending:
        assert phases[-2:] == ["read-value", "read-value"], trace
        for row in trace[-2:]:
            assert (row["mode"], row["target0"], row["target1"]) == (mode, ORIGINAL, SIBLING_TARGET), row


def run_case(qemu, iso, directory, log, scenario):
    evidence = {}
    mode = 3 if scenario == 4 else 2
    with smc_vm_guest(qemu, iso, directory, log) as (command, output):
        fan = partial(read_fan, command)
        ticks = partial(read_ticks, command)
        first = wait_for(fan, lambda s: s["state"] == FAN_ACTIVE and s["samples"] > 0, "two-fan telemetry")
        assert (first["fans"], first["flags"], first["millirpm"], first["fan1_millirpm"]) == (2, 1, 2_280_000, 2_120_000), first
        evidence["sibling_target_before"] = sibling_target(command)
        if scenario == 0:
            offset = len(output)
            refused = run_trial(command, HIGH + 1000)
            assert (refused["state"], refused["outcome"], refused["captured"], refused["writes"], refused["restored"]) == (
                COMPLETE, TRIAL_REFUSED, 1, 0, 0), refused
            rejected = model_trace(output[offset:])
            assert [row["phase"] for row in rejected] == ["metadata"] * 4 + ["read-value"] * 4, rejected
            assert [(wire_key(row), row["value"]) for row in rejected[4:]] == original_reads(mode), rejected
            assert all(row["writes"] == 0 for row in rejected), rejected
            evidence["out_of_range_wire_writes"] = 0

        offset = len(output)
        result = run_trial(command, TRIAL)
        wire = model_trace(output[offset:])
        expected = ((COMPLETE, RESTORED, 1, 4, 0, 1), (COMPLETE, RESTORED_AFTER_ERROR, 1, 4, 1, 1),
                    (LOCKED, UNCERTAIN, 1, 3, 1, 0), (COMPLETE, TRIAL_REFUSED, 0, 0, 0, 0),
                    (COMPLETE, RESTORED, 1, 4, 0, 1))
        assert tuple(result[field] for field in ("state", "outcome", "captured", "writes", "errors", "restored")) == expected[scenario], result
        if result["captured"]:
            assert tuple(result[field] for field in ("mode", "target", "min", "max")) == (mode, ORIGINAL, LOW, HIGH), result
        verify_trial_wire(scenario, wire, result)
        evidence.update(trial=result, wire=wire)

        if result["restored"]:
            before = fan()
            evidence["sibling_target_after"] = sibling_target(command)
            assert b"smc-probe: queued" in command(b"smc-probe als")
            als = wait_for(partial(read_als, command), lambda s: s["state"] != PENDING, "ALS after fan restore")
            assert (als["state"], als["raw_level"], als["error"]) == (DONE, 42, 0) and als["sampled_us"], als
            after = wait_for(fan, lambda s: s["samples"] > before["samples"], "fan sample after restore")
            assert after["state"] == FAN_ACTIVE and after["flags"] == 1 and after["sampled_us"] > before["sampled_us"], after
            assert (after["fans"], after["millirpm"], after["fan1_millirpm"]) == (2, 2_280_000, 2_120_000), after
            evidence.update(als=als, fan_samples_before=before["samples"], fan_samples_after=after["samples"])
        elif scenario == 2:
            stopped = wait_for(fan, lambda s: s["state"] == FAN_FAULT, "quarantined fan worker")
            assert stopped["flags"] == 0 and stopped["error"] == 0x106, stopped
            assert NOT_ADMITTED in command(b"smc-fan-trial 0 5000")
            assert b"smc-probe: unavailable or busy" in command(b"smc-probe als")
            end = ticks() + 100
            wait_for(ticks, lambda tick: tick >= end, "fan quarantine observation window")
            assert read_trial(command) == result and fan() == stopped
            assert b"smc: fan trial unconfirmed; worker quarantined" in output
            evidence["lockout_verified"] = True

    events = model_trace(output)
    assert events[0] == {"fixture": 1, "synthetic": 1, "case": scenario, "fan_count": 2, "mode": mode,
                         "target0": ORIGINAL, "target1": SIBLING_TARGET, "min0": LOW, "max0": HIGH}, events
    phases = [row["phase"] for row in events[1:]]
    writes = phases.count("write-command")
    assert writes == result["writes"]
    sibling_reads = [row["value"] for row in events[1:]
                     if row["phase"] == "read-value" and wire_key(row) == SIBLING]
    assert sibling_reads == [SIBLING_TARGET] * (2 if result["restored"] else 1), sibling_reads
    assert all(row["case"] == scenario for row in events)
    assert all(phase not in {"unexpected-command", "bad-length", "unexpected-write-key",
                             "unexpected-read-key", "unexpected-argument"} for phase in phases), events
    evidence["wire_write_commands"] = writes
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    qemu = shutil.which(args.qemu)
    if not qemu:
        parser.error(f"QEMU executable unavailable: {args.qemu}")
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/smc-fan-smoke"
    out.mkdir(parents=True, exist_ok=True)
    receipt = out / "receipt.json"
    receipt.unlink(missing_ok=True)
    kernel = root / "build/smc-fan-vm/srvros.elf"
    cmdline = "srvros.storage=ram srvros.smc=read-only"
    refused = [("smc-fan-trial 0 5000", NOT_ADMITTED.decode()), ("smc-fan-trial", "smc-fan-trial: state=0 outcome=0 ")]
    results = {}
    with tempfile.TemporaryDirectory(prefix="srvros-fan-", dir="/tmp") as folder:
        temp = Path(folder)
        for name, test_kernel, flags in (("ordinary", None, " srvros.smc-fan-vm=0"), ("fixture-no-opt-in", kernel, "")):
            directory = temp / name
            directory.mkdir()
            iso = build_iso(str(root), str(directory), 800, 600, os.environ.copy(), kernel_path=test_kernel, cmdline=cmdline + flags)
            log = out / f"{name}.log"
            run_guest(qemu, iso, [], refused, log)
            assert b"smc-fan-vm:" not in log.read_bytes()
            results[name] = {"refused": True, "wire_write_commands": 0}
        for scenario, name in enumerate(CASES):
            directory = temp / f"case-{scenario}"
            directory.mkdir()
            iso = build_iso(str(root), str(directory), 800, 600, os.environ.copy(), kernel_path=kernel,
                            cmdline=f"{cmdline} srvros.smc-fan-vm={scenario}")
            results[name] = run_case(qemu, iso, directory, out / f"{name}.log", scenario)
    with kernel.open("rb") as binary:
        kernel_hash = hashlib.file_digest(binary, "sha256").hexdigest()
    receipt.write_text(json.dumps({"fixture_kernel_sha256": kernel_hash, "cases": results}, indent=2) + "\n")
    print(f"SMC two-fan trial: PASS, see {receipt}")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("SMC evidence checks require Python assertions")
    main()
