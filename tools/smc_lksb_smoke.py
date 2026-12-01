#!/usr/bin/env python3
"""Verify the reversible LKSB trial with the disposable QEMU SMC fixture."""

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
    DONE, FAN_ACTIVE, FAN_FAULT, PENDING, PROBE, REFUSED,
    read_als, read_fan, read_ticks, smc_vm_guest, wait_for,
)


CASES = ("healthy", "lost-ack", "failed-restore", "unproven-original", "bad-metadata")
STATUS = re.compile(rb"^smc-keyboard-trial: state=(\d+) outcome=(\d+) writes=(\d+) errors=(\d+) restored=(\d+)\r?$", re.M)
MODEL = re.compile(rb"smc-lksb-vm: ([^\r\n]+)\r?$", re.M)
IDLE, IN_PROGRESS, COMPLETE, LOCKED = range(4)
TRIAL_REFUSED, RESTORED, RESTORED_AFTER_ERROR, UNCERTAIN = range(4)
NOT_ADMITTED = b"smc-keyboard-trial: unavailable or busy"
ORIGINAL = (40, 77)
TRIAL = (60, 77)


def read_trial(command):
    text = command(b"smc-keyboard-trial")
    match = STATUS.search(text)
    assert match, text
    return tuple(map(int, match.groups()))


def run_trial(command, level):
    text = command(f"smc-keyboard-trial {level}".encode())
    assert b"smc-keyboard-trial: queued" in text, text
    return wait_for(partial(read_trial, command), lambda s: s[0] != IN_PROGRESS, f"keyboard trial at level {level}")


def keyboard_metadata(command):
    text = command(b"smc-probe")
    match = PROBE.search(text)
    assert match, text
    kind, state, fan, length, error = (int(match[i], 0) for i in range(1, 6))
    assert (kind, fan, error) == (2, 0, 0), text
    assert b"evidence=metadata-only" in match[6] if state == DONE else not match[6], text
    return state, length


def verify_wire(scenario, output):
    rows = []
    for line in MODEL.findall(output):
        fields = [word.split(b"=", 1) for word in line.split()]
        rows.append({key.decode(): int(value) if value.isdigit() else value.decode() for key, value in fields})
    assert len(rows) == output.count(b"smc-lksb-vm: "), rows
    assert rows[0] == {"fixture": 1, "synthetic": 1, "case": scenario,
                       "seed0": ORIGINAL[0], "seed1": ORIGINAL[1], "proven": int(scenario != 3)}, rows
    events = rows[1:]
    assert all(row["case"] == scenario for row in events), events
    assert [row["at_us"] for row in events] == sorted(row["at_us"] for row in events), events
    reads = {"metadata-complete", "als-metadata-complete", "als-read-start", "als-read-complete"}
    wire = [row for row in events if row["phase"] not in reads]
    assert sum(row["phase"] == "metadata-complete" for row in events) == 1, events
    if scenario >= 3:
        assert not wire and all(row["writes"] == 0 for row in events), events
        return wire

    transaction = ["write-command", "write-key", "write-length", "write-payload"]
    first_ack = ["first-ack-held", "idle-after-lost-ack"] if scenario == 1 else ["write-complete"]
    second_ack = "restore-ack-held" if scenario == 2 else "write-complete"
    assert [row["phase"] for row in wire] == transaction + first_ack + transaction + [second_ack], wire
    start, end = events.index(wire[0]), events.index(wire[-1])
    assert events[start:end + 1] == wire, "SMC reads interleaved with the keyboard trial"
    counts = {(row["fan_reads"], row["als_reads"], row["metadata"]) for row in wire if "fan_reads" in row}
    assert len(counts) == 1, "Read counters advanced during the keyboard trial"
    attempts = (wire[:len(transaction)], wire[-len(transaction)-1:-1])
    for index, (command, key, length, payload) in enumerate(attempts, 1):
        assert command["writes"] == index and key["ordinal"] == length["ordinal"] == payload["ordinal"] == index
        assert bytes(key[f"key{i}"] for i in range(4)) == b"LKSB"
        assert length["length"] == payload["length"] == 2 and payload["command"] == 0x11 and payload["key"] == "LKSB"
        assert (payload["byte0"], payload["byte1"]) == (TRIAL if index == 1 else ORIGINAL)
        applied = index == 1 or scenario != 2
        assert payload["applied"] == applied
        assert (payload["current0"], payload["current1"]) == (ORIGINAL if index == 2 and applied else TRIAL)
    if scenario == 2:
        assert not events[end + 1:], events[end + 1:]
    else:
        assert any(row["phase"] == "als-read-complete" for row in events[end + 1:]), events
    return wire


def run_case(qemu, iso, directory, log, scenario):
    evidence = {}
    with smc_vm_guest(qemu, iso, directory, log) as (command, output):
        fan = partial(read_fan, command)
        ticks = partial(read_ticks, command)
        trial = partial(read_trial, command)
        wait_for(fan, lambda s: s["state"] == FAN_ACTIVE and s["samples"] > 0, "active fan telemetry")

        if scenario == 0:
            assert NOT_ADMITTED in command(b"smc-keyboard-trial 60")
            assert trial() == (IDLE, TRIAL_REFUSED, 0, 0, 0)
            assert b"phase=write-command" not in output
            evidence["refused_without_metadata"] = True
        assert b"smc-probe: queued" in command(b"smc-probe keyboard")
        metadata = wait_for(partial(keyboard_metadata, command), lambda s: s[0] != PENDING, "keyboard metadata")
        assert metadata == ((REFUSED, 0) if scenario == 4 else (DONE, 2)), metadata

        if scenario == 0:
            assert run_trial(command, 101) == (COMPLETE, TRIAL_REFUSED, 0, 0, 0)
            assert b"phase=write-command" not in output, "Out-of-range trial wrote to the controller"
            evidence["out_of_range_wire_writes"] = 0

        if scenario == 4:
            assert NOT_ADMITTED in command(b"smc-keyboard-trial 60")
            result = trial()
        else:
            result = run_trial(command, 60)
        expected = ((COMPLETE, RESTORED, 2, 0, 1), (COMPLETE, RESTORED_AFTER_ERROR, 2, 1, 1),
                    (LOCKED, UNCERTAIN, 2, 1, 0), (COMPLETE, TRIAL_REFUSED, 0, 0, 0),
                    (IDLE, TRIAL_REFUSED, 0, 0, 0))
        assert result == expected[scenario], result
        evidence["trial"] = dict(zip(("state", "outcome", "write_attempts", "errors", "restore_completed"), result))

        if scenario < 2:
            before = fan()
            assert b"smc-probe: queued" in command(b"smc-probe als")
            als = wait_for(partial(read_als, command), lambda s: s["state"] != PENDING, "ALS after restore")
            assert (als["state"], als["raw_level"], als["error"]) == (DONE, 42, 0) and als["sampled_us"], als
            after = wait_for(fan, lambda s: s["samples"] > before["samples"], "fan sample after restore")
            assert after["state"] == FAN_ACTIVE and after["flags"] == 1 and after["millirpm"] == 2_280_000, after
            assert after["sampled_us"] > before["sampled_us"]
            evidence.update(als=als, fan_samples_before=before["samples"], fan_samples_after=after["samples"])
        elif scenario == 2:
            stopped = wait_for(fan, lambda s: s["state"] == FAN_FAULT, "quarantined SMC worker")
            assert stopped["flags"] == 0 and stopped["error"] == 0x105, stopped
            assert NOT_ADMITTED in command(b"smc-keyboard-trial 61")
            assert b"smc-probe: unavailable or busy" in command(b"smc-probe als")
            end = ticks() + 100
            wait_for(ticks, lambda tick: tick >= end, "quarantine observation window")
            assert trial() == result and fan() == stopped
            assert b"smc: keyboard restore unconfirmed; worker quarantined" in output
            evidence["lockout_verified"] = True

    evidence["wire"] = verify_wire(scenario, output)
    evidence["wire_write_commands"] = sum(row["phase"] == "write-command" for row in evidence["wire"])
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    qemu = shutil.which(args.qemu)
    if not qemu:
        parser.error(f"QEMU executable unavailable: {args.qemu}")
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/smc-lksb-smoke"
    out.mkdir(parents=True, exist_ok=True)
    receipt = out / "receipt.json"
    receipt.unlink(missing_ok=True)
    kernel = root / "build/smc-lksb-vm/srvros.elf"
    cmdline = "srvros.storage=ram srvros.smc=read-only"
    refused = [("smc-keyboard-trial 60", NOT_ADMITTED.decode()),
               ("smc-keyboard-trial", "smc-keyboard-trial: state=0 outcome=0 writes=0 errors=0 restored=0")]
    results = {}
    with tempfile.TemporaryDirectory(prefix="srvros-lksb-", dir="/tmp") as folder:
        temp = Path(folder)
        for name, test_kernel, flags in (("ordinary", None, " srvros.smc-lksb-vm=0"), ("fixture-no-opt-in", kernel, "")):
            directory = temp / name
            directory.mkdir()
            iso = build_iso(str(root), str(directory), 800, 600, os.environ.copy(), kernel_path=test_kernel, cmdline=cmdline + flags)
            log = out / f"{name}.log"
            run_guest(qemu, iso, [], refused, log)
            assert b"smc-lksb-vm:" not in log.read_bytes()
            results[name] = {"refused": True, "wire_write_commands": 0}
        for scenario, name in enumerate(CASES):
            directory = temp / f"case-{scenario}"
            directory.mkdir()
            iso = build_iso(str(root), str(directory), 800, 600, os.environ.copy(), kernel_path=kernel,
                            cmdline=f"{cmdline} srvros.smc-lksb-vm={scenario}")
            results[name] = run_case(qemu, iso, directory, out / f"{name}.log", scenario)
    with kernel.open("rb") as binary:
        kernel_hash = hashlib.file_digest(binary, "sha256").hexdigest()
    receipt.write_text(json.dumps({"fixture_kernel_sha256": kernel_hash, "cases": results}, indent=2) + "\n")
    print(f"SMC keyboard-backlight trial: PASS, see {receipt}")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("SMC evidence checks require Python assertions")
    main()
