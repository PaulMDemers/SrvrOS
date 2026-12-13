#!/usr/bin/env python3
"""Verify the live charger preview with a disposable Q35 battery fixture."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from displayd_frame_smoke import stop_process
from displayd_resolution_smoke import build_iso, read_for
from serial_records import complete_lines
from vm_sockets import connect_unix


EVENT = re.compile(
    rb"^charger-policy-event: enabled=(?P<enabled>\d+) action=(?P<action>\S+) "
    rb"reason=(?P<reason>\d+) state=(?P<state>\d+) epoch=(?P<epoch>\d+) "
    rb"generation=(?P<generation>\d+) flags=(?P<flags>\d+) age_us=(?P<age_us>\d+) "
    rb"transitions=(?P<transitions>\d+)\r?$", re.M,
)
STARTING, ACTIVE, STOPPING, STOPPED = 1, 2, 3, 4
VALID, FRESH, STALE, AC, SAMPLING = 1, 2, 4, 8, 16
NO_SAMPLE, NO_AC, RESUME, HOLD, BETWEEN = range(1, 6)
FRESH_US = 6_000_000
FIRMWARE, INHIBIT = b"firmware", b"inhibit-charge"


def verify(log):
    matches = list(EVENT.finditer(log))
    rows = [{key: value if key == "action" else int(value)
             for key, value in match.groupdict().items()} for match in matches]
    assert len(rows) == log.count(b"\ncharger-policy-event: "), "Malformed preview event"
    assert [row["transitions"] for row in rows] == list(range(1, len(rows) + 1)), rows
    assert [(row["epoch"], row["state"], row["generation"]) for row in rows if row["action"] == INHIBIT] == [
        (1, ACTIVE, generation) for generation in (1, 2, 4, 7, 8)
    ], rows

    samples = re.findall(rb"^battery-vm-preview: sample-begin lifetime=(\d+) generation=(\d+) ac=(\d+) "
                         rb"soc=(\d+) at_us=\d+ charger_commands=0\r?$", log, re.M)
    assert [tuple(map(int, sample)) for sample in samples] == [
        (1, generation, ac, soc)
        for generation, (ac, soc) in enumerate(((1, 80), (1, 75), (1, 70), (1, 80),
                                               (0, 75), (1, 75), (1, 80), (1, 80)), 1)
    ] + [(2, 1, 1, 75)], samples

    sequence = iter(rows)

    def require(label, epoch, state, generation, action, reason, cache):
        for row in sequence:
            if (row["enabled"], row["epoch"], row["state"], row["generation"], row["action"], row["reason"]) == (
                1, epoch, state, generation, action, reason,
            ):
                assert row["flags"] & (VALID | FRESH | STALE | AC) == cache, (label, row)
                return dict(row, action=action.decode(), label=label)
        raise AssertionError(f"Missing or out-of-order preview event: {label}")

    plugged = VALID | FRESH | AC
    evidence = [
        require("80% hold", 1, ACTIVE, 1, INHIBIT, HOLD, plugged),
        require("75% retains hold", 1, ACTIVE, 2, INHIBIT, BETWEEN, plugged),
        require("70% resume", 1, ACTIVE, 3, FIRMWARE, RESUME, plugged),
        require("80% rearm before AC loss", 1, ACTIVE, 4, INHIBIT, HOLD, plugged),
        require("AC loss clears hold", 1, ACTIVE, 5, FIRMWARE, NO_AC, VALID | FRESH),
        require("AC return at 75% stays released", 1, ACTIVE, 6, FIRMWARE, BETWEEN, plugged),
        require("80% rearm before expiry", 1, ACTIVE, 7, INHIBIT, HOLD, plugged),
        require("sample ages out while active", 1, ACTIVE, 7, FIRMWARE, NO_SAMPLE, VALID | STALE | AC),
        require("fresh 80% after expiry", 1, ACTIVE, 8, INHIBIT, HOLD, plugged),
        require("stop clears hold", 1, STOPPING, 8, FIRMWARE, NO_SAMPLE, VALID | STALE | AC),
        require("retired", 1, STOPPED, 8, FIRMWARE, NO_SAMPLE, VALID | STALE | AC),
        require("restart begins without old sample", 2, STARTING, 0, FIRMWARE, NO_SAMPLE, 0),
        require("restart at 75% stays released", 2, ACTIVE, 1, FIRMWARE, BETWEEN, plugged),
    ]
    expired = evidence[7]
    assert expired["age_us"] > FRESH_US and expired["flags"] & SAMPLING, expired
    expiry_at = matches[expired["transitions"] - 1].start()
    delay = re.findall(rb"^battery-vm-preview: delay-(begin|end) lifetime=1 generation=8 at_us=(\d+)\r?$", log, re.M)
    assert [kind for kind, _ in delay] == [b"begin", b"end"] and int(delay[1][1]) - int(delay[0][1]) >= 5_000_000, delay
    assert log.index(b"battery-vm-preview: delay-begin") < expiry_at < log.index(b"battery-vm-preview: delay-end")
    assert all(row["age_us"] <= FRESH_US for row in evidence if row["flags"] & FRESH), evidence
    receipts = re.findall(rb"^battery-vm-preview: receipt lifetime=(\d+) charger_commands=(\d+)\r?$", log, re.M)
    assert receipts == [(b"1", b"0"), (b"2", b"0")], receipts
    retired = re.findall(rb"^battery-service: retired epoch=(\d+) attempts=\d+ rejected=0 queries=\d+ "
                         rb"notifications=\d+ attached=1 detached=1 heap=0 errors=0 denied=0\r?$", log, re.M)
    assert retired == [b"1", b"2"], retired
    return evidence


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / "build/review/charger-policy-smoke"
    out.mkdir(parents=True, exist_ok=True)
    receipt = out / "receipt.json"
    receipt.unlink(missing_ok=True)
    log = bytearray()

    with tempfile.TemporaryDirectory(prefix="srvros-preview-", dir="/tmp") as folder:
        temp = Path(folder)
        asl = root / "tools/fixtures/acpi/battery-runtime.asl"
        (temp / "battery.asl").write_text("#define BATTERY_FAULT 93\n" + asl.read_text())
        subprocess.run(["iasl", "-p", str(temp / "battery"), str(temp / "battery.asl")],
                       check=True, stdout=subprocess.DEVNULL)
        kernel = root / "build/acpi-battery/vm.elf"
        iso = build_iso(str(root), folder, 800, 600, os.environ.copy(), kernel_path=kernel,
                        cmdline="srvros.storage=ram")
        command = ["qemu-system-x86_64", "-M", "q35", "-m", "512M", "-cdrom", iso, "-boot", "d",
                   "-nic", "none", "-acpitable", f"file={temp / 'battery.aml'}", "-serial",
                   f"unix:{temp / 'serial'},server=on,wait=off", "-qmp", f"unix:{temp / 'qmp'},server=on,wait=off",
                   "-display", "none", "-monitor", "none", "-no-reboot"]
        with (out / "qemu.log").open("wb") as errors:
            process = subprocess.Popen(command, stdout=errors, stderr=errors)
            try:
                with connect_unix(temp / "serial", 20) as serial:
                    serial.settimeout(.05)
                    qmp = QMP(temp / "qmp")
                    try:
                        def wait_for(pattern, start, seconds=45, boot=False):
                            began = time.monotonic()
                            while time.monotonic() - began < seconds and process.poll() is None:
                                log.extend(read_for(serial, .1))
                                if re.search(pattern, complete_lines(log[start:])):
                                    return
                                if b"battery: HALTED" in log or b"battery-preview-test: REFUSED" in log:
                                    break
                                if boot:
                                    qmp.boot_if_menu_stalled(log, time.monotonic() - began)
                            raise RuntimeError(f"Missing {pattern!r}, see {out / 'serial.log'}")

                        def send(command, expected, seconds=45):
                            start = len(log)
                            serial.sendall(command + b"\n")
                            wait_for(expected, start, seconds)

                        wait_for(rb"srvros monitor ready", 0, 60, boot=True)
                        send(b"charger-policy 70 80", rb"charger-policy: preview=1 action=firmware reason=no-fresh-battery-sample")
                        send(b"acpiruntime battery-preview-start", rb"battery-preview-test: started")
                        # Consume autonomous serial receipts. Send no preview or status query during either lifetime.
                        wait_for(rb"charger-policy-event: enabled=1 action=inhibit-charge reason=4 state=2 epoch=1 generation=8 ", 0)
                        send(b"acpiruntime battery-preview-stop", rb"battery-preview-test: stopped")
                        send(b"acpiruntime battery-preview-start", rb"battery-preview-test: started")
                        wait_for(rb"charger-policy-event: enabled=1 action=firmware reason=5 state=2 epoch=2 generation=1 ", 0)
                        send(b"acpiruntime battery-preview-stop", rb"battery-preview-test: stopped")
                        send(b"charger-policy", rb"charger-policy: preview=1 action=firmware reason=no-fresh-battery-sample")
                        send(b"charger-policy off", rb"charger-policy: preview=1 action=firmware reason=off")
                        qmp.call("quit")
                        assert process.wait(timeout=10) == 0
                    finally:
                        qmp.stream.close()
                        qmp.sock.close()
            finally:
                stop_process(process)
                (out / "serial.log").write_bytes(log)

    evidence = verify(bytes(log))
    with kernel.open("rb") as binary:
        kernel_sha256 = hashlib.file_digest(binary, "sha256").hexdigest()
    receipt.write_text(json.dumps({"kernel_sha256": kernel_sha256, "evidence": evidence,
                                   "charger_commands": [0, 0], "preview_queries_during_service": 0},
                                  indent=2) + "\n")
    print(f"Live charger preview: PASS, see {receipt}")


if __name__ == "__main__":
    main()
