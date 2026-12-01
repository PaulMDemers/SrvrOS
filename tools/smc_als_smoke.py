#!/usr/bin/env python3
"""Verify the serialized ambient-light readout in a disposable QEMU guest."""

import argparse
from contextlib import contextmanager
from functools import partial
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import stop_process
from displayd_resolution_smoke import build_iso, has_fatal_exception, read_for
from lower_device_smoke import run_guest
from vm_sockets import connect_unix


PROBE = re.compile(rb"^smc-probe: kind=(\d+) state=(\d+) fan=(\d+) length=(\d+) error=(\S+)([^\r\n]*)\r?$", re.M)
FAN = re.compile(rb"^smc: state=(\d+) flags=(\S+) fans=(\d+) fan_millirpm=(\d+) "
                 rb"sample_us=(\d+) samples=(\d+) transactions=(\d+) failures=(\d+) error=(\d+)", re.M)
MODEL = re.compile(rb"smc-als-vm: phase=(\S+) metadata=(\d+) values=(\d+) fan_reads=(\d+) "
                   rb"write_keys=(\d+) at_us=(\d+)\r?$", re.M)
FIXTURE_RECORD = re.compile(rb"smc-(?:als|lksb|fan)-vm: [^\r\n]+\r?\n")
READINGS = [(6, "dark", 2), (6, "bright", 180), (10, "dark", 37), (10, "bright", 900)]
PENDING, DONE, REFUSED, FAULT = range(1, 5)
FAN_ACTIVE, FAN_FAULT = 3, 4
SMC_DEADLINE = 1


def wait_for(receive, predicate, label):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        value = receive()
        if predicate(value):
            return value
    raise RuntimeError(f"SMC did not reach {label}")


@contextmanager
def smc_vm_guest(qemu, iso, directory, log):
    serial_path, qmp_path = directory / "serial", directory / "qmp"
    output = bytearray()
    with log.with_suffix(".qemu.log").open("wb") as errors:
        process = subprocess.Popen([
            qemu, "-M", "q35", "-m", "512", "-cdrom", iso, "-boot", "d", "-display", "none", "-nic", "none",
            "-no-reboot", "-monitor", "none", "-device", "qemu-xhci", "-serial", f"unix:{serial_path},server=on,wait=off",
            "-qmp", f"unix:{qmp_path},server=on,wait=off",
        ], stdout=errors, stderr=errors)
        try:
            with connect_unix(serial_path, 20) as serial:
                serial.settimeout(.05)
                qmp = QMP(qmp_path)
                try:
                    began = time.monotonic()
                    while b"srv> " not in output and time.monotonic() - began < 60:
                        output.extend(read_for(serial, .1))
                        qmp.boot_if_menu_stalled(output, time.monotonic() - began)
                    assert b"srvros monitor ready" in output and b"srv> " in output, "Guest boot failed"

                    def command(text):
                        start = len(output)
                        serial.sendall(text + b"\n")
                        echo = b"\rsrv> " + text + b"\r\n"
                        deadline = time.monotonic() + 5
                        while time.monotonic() < deadline and process.poll() is None:
                            output.extend(read_for(serial, .1))
                            # Test fixture logs can interrupt the monitor's multi-part output.
                            # Keep the original transcript for the wire-level checks.
                            response = FIXTURE_RECORD.sub(b"", output[start:])
                            after_echo = response.partition(echo)[2]
                            body, prompt, _ = after_echo.partition(b"srv> ")
                            if prompt:
                                assert not has_fatal_exception(body.decode(errors="replace")), body
                                return body
                        raise RuntimeError(f"No complete response to {text!r}, see {log}")

                    yield command, output
                    assert qmp.call("quit") == {} and process.wait(timeout=10) == 0
                finally:
                    qmp.stream.close()
                    qmp.sock.close()
        finally:
            stop_process(process)
            log.write_bytes(output)


def read_als(command):
    text = command(b"smc-probe")
    match = PROBE.search(text)
    assert match, text
    kind, state, fan, length, error = (int(match[i], 0) for i in range(1, 6))
    assert kind == 1 and fan == 0, text
    fields = dict(re.findall(rb"(\w+)=([0-9]+)", match[6]))
    if state != DONE:
        assert b"alv0_raw_level=" not in match[6] and b"sampled_us=" not in match[6] and b"data=" not in match[6], text
    return {"state": state, "length": length, "error": error,
            "raw_level": int(fields[b"alv0_raw_level"]) if b"alv0_raw_level" in fields else None,
            "sampled_us": int(fields[b"sampled_us"]) if b"sampled_us" in fields else None}


def read_fan(command):
    text = command(b"smc")
    match = FAN.search(text)
    assert match, text
    result = dict(zip(("state", "flags", "fans", "millirpm", "sampled_us", "samples", "transactions", "failures", "error"),
                      (int(field, 0) for field in match.groups())))
    if result["fans"] == 2:
        pair = re.search(rb"^smc-fans: fan0_millirpm=(\d+) fan1_millirpm=(\d+) flags=(\S+) "
                         rb"sample_us=(\d+) samples=(\d+)\r?$", text, re.M)
        assert pair, text
        fan0, fan1, flags, sampled, samples = (int(field, 0) for field in pair.groups())
        assert (fan0, flags, sampled, samples) == (result["millirpm"], result["flags"], result["sampled_us"], result["samples"]), text
        result["fan1_millirpm"] = fan1
    return result


def read_ticks(command):
    text = command(b"ticks")
    match = re.search(rb"^ticks: (\d+)\r?$", text, re.M)
    assert match, text
    return int(match[1])


def run_sensor_checks(qemu, iso, directory, log):
    with smc_vm_guest(qemu, iso, directory, log) as (command, output):
        fan = partial(read_fan, command)
        probe = partial(read_als, command)
        ticks = partial(read_ticks, command)
        wait_for(fan, lambda s: s["state"] == FAN_ACTIVE and s["samples"] > 0, "active fan telemetry")
        readings = []
        for length, light, level in READINGS:
            assert b"smc-probe: queued" in command(b"smc-probe als")
            result = wait_for(probe, lambda s: s["state"] != PENDING, f"{length}-byte {light} reading")
            assert (result["state"], result["length"], result["error"], result["raw_level"]) == (DONE, length, 0, level), result
            assert result["sampled_us"] and probe() == result, result
            readings.append({"light": light, **result})

        assert b"smc-probe: queued" in command(b"smc-probe als")
        rejected = wait_for(probe, lambda s: s["state"] != PENDING, "metadata refusal")
        assert (rejected["state"], rejected["length"], rejected["error"]) == (REFUSED, 0, 0), rejected
        fan_before = fan()
        fan_after = wait_for(fan, lambda s: s["samples"] > fan_before["samples"], "fan sample after refusal")
        assert fan_before["state"] == fan_after["state"] == FAN_ACTIVE
        assert fan_before["flags"] == fan_after["flags"] == 1 and fan_after["sampled_us"] > fan_before["sampled_us"]
        assert fan_before["millirpm"] == fan_after["millirpm"] == 2_280_000

        assert b"smc-probe: queued" in command(b"smc-probe als")
        failed = wait_for(probe, lambda s: s["state"] != PENDING, "ambient-light timeout")
        assert (failed["state"], failed["length"], failed["error"]) == (FAULT, 0, SMC_DEADLINE), failed
        quarantined = fan()
        assert quarantined["state"] == FAN_FAULT and quarantined["flags"] == 0 and quarantined["error"] == SMC_DEADLINE, quarantined
        assert b"smc-probe: unavailable or busy" in command(b"smc-probe als")
        cutoff = ticks() + 100  # Wait through a normal fan sampling period.
        wait_for(ticks, lambda tick: tick >= cutoff, "quarantined service observation window")
        assert probe() == failed and fan() == quarantined

    assert output.count(b"smc-als-vm: fixture=1 synthetic=1 fan_count=1") == 1
    phases = [(phase, *(int(value) for value in values)) for phase, *values in MODEL.findall(output)]
    assert len(phases) == output.count(b"smc-als-vm: phase="), phases
    assert [phase[0] for phase in phases] == [b"metadata-complete", b"value-complete"] * 4 + [
        b"metadata-complete", b"metadata-complete", b"held-value",
    ], phases
    assert all(phase[4] == 0 for phase in phases), phases
    metadata = [phase for phase in phases if phase[0] == b"metadata-complete"]
    assert [(phase[1], phase[2]) for phase in metadata] == list(enumerate((0, 1, 2, 3, 4, 4), 1)), phases
    assert metadata[-1][3] > metadata[-2][3] and phases[-1][1:3] == (6, 5), phases
    times = [reading["sampled_us"] for reading in readings]
    completed = [phase[5] for phase in phases if phase[0] == b"value-complete"]
    assert all(a < b for a, b in zip(times, times[1:])), times
    assert all(sampled >= received for sampled, received in zip(times, completed)), (times, completed)
    return {"readings": readings, "metadata_refused": rejected, "fan_samples_before": fan_before["samples"],
            "fan_samples_after": fan_after["samples"], "timeout": failed, "quarantined_fan": quarantined,
            "smc_key_writes": max(phase[4] for phase in phases)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    qemu = shutil.which(args.qemu)
    if not qemu:
        parser.error(f"QEMU executable unavailable: {args.qemu}")
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/smc-als-smoke"
    out.mkdir(parents=True, exist_ok=True)
    receipt = out / "receipt.json"
    receipt.unlink(missing_ok=True)
    kernel = root / "build/smc-als-vm/srvros.elf"
    cmdline = "srvros.storage=ram srvros.smc=read-only"
    with tempfile.TemporaryDirectory(prefix="srvros-smc-als-", dir="/tmp") as folder:
        standard = build_iso(str(root), folder, 800, 600, os.environ.copy(), cmdline=cmdline)
        run_guest(qemu, standard, [], [("smc", "smc: state=1 "),
                                     ("smc-probe als", "smc-probe: unavailable or busy"),
                                     ("smc-probe", "smc-probe: kind=0 state=0 ")], out / "standard.log")
        assert b"smc-als-vm:" not in (out / "standard.log").read_bytes(), "Fixture active in the ordinary kernel"
    with tempfile.TemporaryDirectory(prefix="srvros-smc-als-", dir="/tmp") as folder:
        fixture = Path(folder)
        iso = build_iso(str(root), str(fixture), 800, 600, os.environ.copy(), kernel_path=kernel, cmdline=cmdline)
        result = run_sensor_checks(qemu, iso, fixture, out / "fixture.log")
    with kernel.open("rb") as binary:
        result["fixture_kernel_sha256"] = hashlib.file_digest(binary, "sha256").hexdigest()
    result["ordinary_qemu_gate_refused"] = True
    receipt.write_text(json.dumps(result, indent=2) + "\n")
    print(f"SMC ambient-light readout: PASS, see {receipt}")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("SMC evidence checks require Python assertions")
    main()
