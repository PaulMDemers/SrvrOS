"""Observe EFI disconnect and stalled handoff in disposable, unconnected Q35 guests."""

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time

from test_intel_peer_dma_q35 import Qtest, connect, wait_for


RELEASE = "released target=0 peer=3 disk=ok command=7\n"
CASES = {
    "unbound": (0xa1, "fixture driver=0 peer=3 disk=ok writes=0\nPASS\n"),
    "wrong_driver": (0xa2, "refused driver=1 target=3 peer=3 disk=ok writes=0\nPASS\n"),
    "released": (0xa3, RELEASE),
    "fenced": (0xa4, RELEASE + "fenced exclusive=1 target=0 peer=3 disk=ok command=1027 writes=1\n"),
    "silent": (0xa6, RELEASE),
    "recovery": (0xa5, "fixture driver=1 peer=3 disk=ok writes=0\nPASS\n"),
}
STALLS = {"released": 7, "fenced": 0x403, "silent": 0x403}
OVMF = Path("/usr/share/OVMF")


def prepare(directory, app):
    disk = directory / "esp.img"
    with disk.open("xb") as image:
        image.truncate(48 << 20)
    marker = directory / "CHECK.TXT"
    marker.write_bytes(b"SrvrOS disposable Q35 firmware release fixture\n")
    for args in (["mkfs.vfat", disk], ["mmd", "-i", disk, "::EFI", "::EFI/BOOT"],
                 ["mcopy", "-i", disk, app, "::EFI/BOOT/BOOTX64.EFI"],
                 ["mcopy", "-i", disk, marker, "::CHECK.TXT"]):
        subprocess.run(args, check=True, stdout=subprocess.DEVNULL, timeout=15)
    return disk


@contextmanager
def channel(path):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(1)
        wait_for(lambda: connect(sock, path), f"waiting for {path.name}")
        with sock.makefile("rwb") as stream:
            yield stream


def qmp(stream, operation, **kwargs):
    stream.write((json.dumps({"execute": operation, "arguments": kwargs}) + "\n").encode())
    stream.flush()
    for _ in range(16):
        reply = json.loads(stream.readline())
        if "event" not in reply:
            return reply["return"]
    raise RuntimeError("QMP event flood")


def observe(monitor, pci, command):
    if not qmp(monitor, "query-status")["running"]:
        raise RuntimeError("VM paused externally")
    registers = qmp(monitor, "human-monitor-command", **{"command-line": "info registers"})
    flags = re.search(r"\b[ER]FL=([0-9a-fA-F]+)", registers)
    if not flags or int(flags[1], 16) & 0x200 or "HLT=1" not in registers:
        raise RuntimeError(f"expected halted CPU with IF clear, got {registers[:500]}")
    for rid, identity, expected in ((0x28, 0x100e8086, command), (0x30, 0x100e8086, 7),
                                    (0xfa, 0x29228086, 7)):
        address = 0x80000000 | rid << 8
        pci.command("outl", 0xcf8, address)
        if pci.command("inl", 0xcfc) != identity:
            raise RuntimeError(f"unexpected PCI device at {rid:#x}")
        pci.command("outl", 0xcf8, address | 4)
        actual = pci.command("inw", 0xcfc)
        if actual != expected:
            raise RuntimeError(f"PCI {rid:#x} command {actual:#x}, expected {expected:#x}")


def supervise(proc, directory, command):
    # The guest cannot report its own halt or initiate the recovery.
    start = time.monotonic()
    with channel(directory / "qmp") as monitor, channel(directory / "pci") as stream:
        if "QMP" not in json.loads(monitor.readline()):
            raise RuntimeError("missing QMP greeting")
        qmp(monitor, "qmp_capabilities")
        pci = Qtest(stream)
        for delay in (0.1, 0.8):
            time.sleep(max(0, start + delay - time.monotonic()))
            observe(monitor, pci, command)
        time.sleep(max(0, start + 1.5 - time.monotonic()))
        if proc.poll() is not None:
            raise RuntimeError("unexpected guest exit")
        proc.kill()
        status = proc.wait(timeout=1)
    elapsed = time.monotonic() - start
    if status != -9 or not 1.5 <= elapsed <= 3:
        raise RuntimeError(f"external stop failed {status=} {elapsed=}")
    print(f"host verified halted CPU, IF clear, target={command:#x} peer=7 SATA=7, stopped in {elapsed:.3f}s")


def expected_accesses(name):
    """Exact config trace beginning with the last pre-decision peer, disk and target reads."""
    target = "e1000 00:05.0"
    peer = "e1000 00:06.0"
    sata = "ich9-ahci 00:1f.2"

    def read(device, offset, value):
        return f"pci_cfg_read {device} @{offset:#x} -> {value:#x}"

    def identity(device):
        return read(device, 0, 0x29228086 if device == sata else 0x100e8086)

    peers = [read(peer, 4, 7), identity(peer), read(sata, 4, 0x100007), identity(sata)]
    card = [read(target, 4, 7), identity(target)]
    expected = peers + card
    if name == "wrong_driver" or name in STALLS:
        expected += card + peers
    if name in ("fenced", "silent"):
        expected += [identity(target), read(target, 4, 7), f"pci_cfg_write {target} @0x4 <- 0x403"]
        if name == "fenced":
            expected += [read(target, 4, 0x403)] + peers
    if name in STALLS:
        # Two external qtest samples. The supervisor reads the low word at offset 4.
        command = STALLS[name]
        expected += [identity(target), read(target, 4, command), identity(peer), read(peer, 4, 7),
                     identity(sata), read(sata, 4, 7)] * 2
    return expected


def verify_trace(name, lines):
    expected = expected_accesses(name)
    start = expected[:6]
    matches = [i for i, line in enumerate(lines) if line == start[0] and lines[i:i+6] == start]
    if len(matches) != 1 or lines[matches[0]:] != expected:
        raise RuntimeError(f"{name} lost or unexpected PCI config access during handoff")


def boot(directory, disk, name, tcg):
    mode, body = CASES[name]
    expected = f"scenario {name}\n{body}".encode()
    trace = directory / "result"
    nvram = directory / "vars"
    shutil.copyfile(OVMF / "OVMF_VARS_4M.fd", nvram)
    events = directory / "events"
    events.write_text("pci_cfg_read\npci_cfg_write\n")
    args = [
        "qemu-system-x86_64", "-nodefaults", "-display", "none", "-no-reboot",
        "-trace", f"events={events},file={directory / 'trace'}",
        "-machine", "q35", "-m", "512M", "-nic", "none", "-accel", "tcg" if tcg else "kvm",
        "-cpu", "max" if tcg else "host",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF}/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={nvram}",
        "-drive", f"if=none,format=raw,file={disk},id=esp", "-device", "ide-hd,drive=esp,bus=ide.0,bootindex=1",
        "-device", "e1000,addr=05.0,mac=52:54:00:01:02:03",
        "-device", "e1000,addr=06.0,mac=52:54:00:01:02:04",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=4", "-chardev", f"file,id=debug,path={trace}",
        "-device", f"isa-debugcon,chardev=debug,readback={mode:#x}",
        "-qtest", f"unix:{directory}/pci,server=on,wait=off", "-qtest-log", "/dev/null",
        "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
    ]
    halted = name in STALLS
    with subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL) as proc:
        try:
            deadline = time.monotonic() + (60 if tcg else 20)
            while proc.poll() is None:
                data = trace.read_bytes() if trace.exists() else b""
                if not expected.startswith(data) or time.monotonic() > deadline:
                    raise RuntimeError(f"{name} unexpected or timed out {data!r}")
                if halted and data == expected:
                    supervise(proc, directory, STALLS[name])
                    break
                time.sleep(0.02)
            else:
                if halted or proc.returncode != 33:
                    raise RuntimeError(f"{name} exited {proc.returncode}, {trace.read_bytes()!r}")
            if trace.read_bytes() != expected:
                raise RuntimeError(f"{name} unexpected final guest transcript")
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=3)
    verify_trace(name, (directory / "trace").read_text().splitlines())
    print(expected.decode().strip(), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("--tcg", action="store_true")
    args = parser.parse_args()
    tcg = args.tcg or not os.access("/dev/kvm", os.R_OK | os.W_OK)
    with tempfile.TemporaryDirectory(dir="/tmp") as tmp:
        root = Path(tmp)
        disk = prepare(root, args.app)
        digest = hashlib.sha256(disk.read_bytes()).digest()
        sequence = ["unbound", "wrong_driver"]
        for stall in STALLS:
            sequence.extend((stall, "recovery"))
        for index, name in enumerate(sequence):
            stage = root / str(index)
            stage.mkdir()
            boot(stage, disk, name, tcg)
            if hashlib.sha256(disk.read_bytes()).digest() != digest:
                raise RuntimeError(f"{name} changed the SATA image")
    print("PASS Q35 EFI release, three external stops and fresh boots, unchanged SATA image")


if __name__ == "__main__":
    main()
