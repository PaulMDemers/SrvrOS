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

import pro112_efi_active as active
import pro112_efi_snp as snp
import pro112_efi_exit as handoff
from test_intel_peer_dma_q35 import Qtest, connect, wait_for


RELEASE = "released target=0 peer=3 disk=ok command=7\n"
FENCE = "fenced exclusive=1 target=0 peer=3 disk=ok command=1027 writes=1\n"
CASES = {
    "unbound": (0xa1, "fixture driver=0 peer=3 disk=ok writes=0\nPASS\n"),
    "wrong_driver": (0xa2, "refused driver=1 target=3 peer=3 disk=ok writes=0\nPASS\n"),
    "released": (0xa3, RELEASE),
    "fenced": (0xa4, RELEASE + FENCE),
    "silent": (0xa6, RELEASE),
    "write_blocked": (0xa8, active.ARENA + "refused head=1 writeback=0 fault=0\n"),
    "half_drain": (0xa9, active.QUEUED + "refused incomplete drain\n"),
    "gap_halt": (0xaa, active.RETIRED + RELEASE),
    "contained": (0xa7, active.RETIRED + RELEASE + "blocked read=1 writeback=0 intx=clear\n" + FENCE),
    "snp_unknown": (0xab, snp.message("snp_unknown")),
    "snp_missing": (0xac, snp.message("snp_missing")),
    "snp_split": (0xae, snp.message("snp_split")),
    "snp_matched": (0xad, snp.message("snp_matched")),
    "snp_late": (0xaf, snp.message("snp_late") + RELEASE),
    "snp_collected": (0xb0, snp.message("snp_collected") + RELEASE),
    "snp_guarded": (0xb1, snp.message("snp_guarded") + RELEASE),
    "snp_stolen": (0xb2, snp.message("snp_stolen")),
    "snp_outside": (0xb3, snp.message("snp_outside")),
    "snp_hidden": (0xb4, snp.message("snp_hidden")),
    **{name: (mode, handoff.message(name)) for mode, name in enumerate(snp.EXIT, 0xb5)},
    "recovery": (0xa5, "fixture driver=1 peer=3 disk=ok writes=0\nPASS\n"),
}
STALLS = {"released": 7, "fenced": 0x403, "silent": 0x403,
          "write_blocked": 7, "half_drain": 7, "gap_halt": 7, "contained": 0x403,
          **dict.fromkeys(snp.ALL, 7), **dict.fromkeys(snp.EXIT, 0x403)}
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


def commands(name):
    if name in snp.EXIT:
        return STALLS[name], 0x407 if handoff.COUNTS[name] else 0x403, 0x403
    return STALLS[name], 7, 7


def observe(monitor, pci, command, peer, disk):
    if not qmp(monitor, "query-status")["running"]:
        raise RuntimeError("VM paused externally")
    registers = qmp(monitor, "human-monitor-command", **{"command-line": "info registers"})
    flags = re.search(r"\b[ER]FL=([0-9a-fA-F]+)", registers)
    if not flags or int(flags[1], 16) & 0x200 or "HLT=1" not in registers:
        raise RuntimeError(f"expected halted CPU with IF clear, got {registers[:500]}")
    for rid, identity, expected in ((0x28, 0x100e8086, command), (0x30, 0x100e8086, peer),
                                    (0xfa, 0x29228086, disk)):
        address = 0x80000000 | rid << 8
        pci.command("outl", 0xcf8, address)
        if pci.command("inl", 0xcfc) != identity:
            raise RuntimeError(f"unexpected PCI device at {rid:#x}")
        pci.command("outl", 0xcf8, address | 4)
        actual = pci.command("inw", 0xcfc)
        if actual != expected:
            raise RuntimeError(f"PCI {rid:#x} command {actual:#x}, expected {expected:#x}")


def supervise(proc, directory, name, firmware):
    command, peer, disk = commands(name)
    # The guest cannot report its own halt or initiate the recovery.
    start = time.monotonic()
    with channel(directory / "qmp") as monitor, channel(directory / "pci") as stream:
        if "QMP" not in json.loads(monitor.readline()):
            raise RuntimeError("missing QMP greeting")
        qmp(monitor, "qmp_capabilities")
        pci = Qtest(stream)

        def info(device):
            return qmp(monitor, "human-monitor-command", **{"command-line": f"info {device}"})

        previous = None
        for delay in (0.1, 0.8):
            time.sleep(max(0, start + delay - time.monotonic()))
            observe(monitor, pci, command, peer, disk)
            if name in active.CASES:
                active.observe(name, pci, info)
            if name in snp.EXIT:
                handoff.observe(name, pci, firmware)
            if name in snp.ALL:
                current = snp.observe(name, pci, 3 if name in snp.CHECKPOINTS else None)
                if previous is not None and previous != current:
                    raise RuntimeError("firmware queue changed after halt")
                previous = current
        time.sleep(max(0, start + 1.5 - time.monotonic()))
        if proc.poll() is not None:
            raise RuntimeError("unexpected guest exit")
        proc.kill()
        status = proc.wait(timeout=1)
    elapsed = time.monotonic() - start
    if status != -9 or not 1.5 <= elapsed <= 3:
        raise RuntimeError(f"external stop failed {status=} {elapsed=}")
    print(f"host verified halted CPU, IF clear, target={command:#x} peer={peer:#x} SATA={disk:#x}, stopped in {elapsed:.3f}s")


def expected_accesses(name, firmware=None):
    """Ordered PCI, DMA and interrupt trace beginning with the last pre-decision peer, disk and target reads."""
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
    if name in active.CASES or name in snp.EXIT:
        for device, bar, irq in zip((target, peer), active.BARS, (0x10a, 0x10b)):
            expected += [read(device, 0x10, bar), read(device, 0x34, 0), read(device, 0x3c, irq)]
    if name in snp.EXIT:
        expected += handoff.accesses(name, (target, peer, sata), firmware)
    if name in active.CASES:
        expected += active.before_release(name)
    challenge = name in ("gap_halt", "contained")
    fence = name in ("fenced", "silent", "contained")
    if name in ("wrong_driver", "released", "snp_late", "snp_collected", "snp_guarded") or challenge or fence:
        expected += card + peers
    if challenge:
        expected += active.transfer(1)
    if challenge or fence:
        expected += [identity(target), read(target, 4, 7)]
    if challenge:
        expected += active.challenge(name)
    if fence:
        expected.append(f"pci_cfg_write {target} @0x4 <- 0x403")
        if challenge:
            expected += active.reroute()
        if name != "silent":
            expected += [read(target, 4, 0x403)] + peers
        if challenge:
            expected += active.transfer(1)
    if name in STALLS:
        # Two external qtest samples. The supervisor reads the low word at offset 4.
        sample = []
        for device, value in zip((target, peer, sata), commands(name)):
            sample += [identity(device), read(device, 4, value)]
        expected += sample * 2
    return expected


def verify_trace(name, lines, firmware=None):
    expected = expected_accesses(name, firmware)
    if name in active.CASES:
        lines = list(active.relevant(lines))
    start = expected[:6]
    matches = [i for i, line in enumerate(lines) if line == start[0] and lines[i:i+6] == start]
    if len(matches) != 1:
        raise RuntimeError(f"{name} missing or duplicated handoff start")
    if name in snp.EXIT and any(line.startswith("vtd_") for line in lines[:matches[0]]):
        raise RuntimeError("unexpected VT-d activity before handoff")
    actual = lines[matches[0]:]
    if actual != expected:
        i = next((i for i, pair in enumerate(zip(actual, expected)) if pair[0] != pair[1]),
                 min(len(actual), len(expected)))
        raise RuntimeError(f"{name} unexpected handoff event {i}, {actual[i:i+2]} expected {expected[i:i+2]}")


def boot(directory, disk, name, tcg, *, recovered_from=None):
    mode, body = CASES[name]
    expected = f"scenario {name}\n{body}".encode()
    trace = directory / "result"
    nvram = directory / "vars"
    shutil.copyfile(OVMF / "OVMF_VARS_4M.fd", nvram)
    events = directory / "events"
    extra = active.EVENTS if name in active.CASES else ()
    if name in snp.EXIT:
        extra = handoff.EVENTS
    events.write_text("\n".join(("pci_cfg_read", "pci_cfg_write", *extra)) + "\n")
    # Preserve the machine configuration across each stop and fresh boot.
    profile = recovered_from if name == "recovery" else name
    iommu = profile in active.CASES or profile in snp.EXIT
    isolated = profile in snp.ALL
    machine = "q35,kernel-irqchip=split" if iommu and not tcg else "q35"
    args = [
        "qemu-system-x86_64", "-nodefaults", "-display", "none", "-no-reboot",
        "-trace", f"events={events},file={directory / 'trace'}",
        "-machine", machine, "-m", "512M", "-nic", "none", "-accel", "tcg" if tcg else "kvm",
        "-cpu", "max" if tcg else "host",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF}/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={nvram}",
        "-drive", f"if=none,format=raw,file={disk},id=esp", "-device", "ide-hd,drive=esp,bus=ide.0,bootindex=1",
        "-device", "e1000,addr=05.0,mac=52:54:00:01:02:03" + (",netdev=sealed" if isolated else ""),
        "-device", "e1000,addr=06.0,mac=52:54:00:01:02:04",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=4", "-chardev", f"file,id=debug,path={trace}",
        "-device", f"isa-debugcon,chardev=debug,readback={mode:#x}",
        "-qtest", f"unix:{directory}/pci,server=on,wait=off", "-qtest-log", "/dev/null",
        "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
    ]
    if iommu:
        args += ["-device", "intel-iommu,aw-bits=48,intremap=off"]
    if isolated:
        args += ["-netdev", "hubport,id=sealed,hubid=0", "-object",
                 f"filter-dump,id=witness,netdev=sealed,file={directory / 'frames'}"]
    halted = name in STALLS
    with subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL) as proc:
        try:
            deadline = time.monotonic() + (60 if tcg else 20)
            step, previous = 1, None
            while proc.poll() is None:
                data = trace.read_bytes() if trace.exists() else b""
                if not expected.startswith(data) or time.monotonic() > deadline:
                    raise RuntimeError(f"{name} unexpected or timed out {data!r}")
                if name in snp.CHECKPOINTS and step <= 2:
                    marker = (f"scenario {name}\n" + snp.checkpoints(step)).encode()
                    if len(data) > len(marker):
                        raise RuntimeError("skipped SNP checkpoint")
                    if data == marker:
                        count = snp.due(name, step)
                        snp.capture((directory / "frames").read_bytes(), count)
                        with channel(directory / "pci") as stream:
                            previous = snp.acknowledge(name, Qtest(stream), previous)
                        print(f"{name} verified {count} frame(s), ring head={previous[1]}, "
                              f"private copy reuse={int(name in snp.LATE and step == 2)}", flush=True)
                        step += 1
                if name in snp.EXIT and step in (3, 4):
                    suffix = handoff.SEND if step == 3 else handoff.MARKER
                    marker = (f"scenario {name}\n" + snp.message(name) + suffix).encode()
                    if len(data) > len(marker):
                        raise RuntimeError("skipped exit checkpoint")
                    if data == marker:
                        snp.capture((directory / "frames").read_bytes(), 3, frames=handoff.FRAMES)
                        with channel(directory / "pci") as stream:
                            if step == 3:
                                previous = handoff.firmware_send(name, Qtest(stream), previous)
                                print(f"{name} verified firmware frame, ring={previous[0]:#x} head={previous[1]}",
                                      flush=True)
                            else:
                                handoff.observe(name, Qtest(stream), previous, checkpoint=True)
                        step += 1
                if halted and data == expected:
                    supervise(proc, directory, name, previous)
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
    verify_trace(name, (directory / "trace").read_text().splitlines(), previous)
    if name in snp.ALL:
        frames = handoff.FRAMES if name in snp.EXIT else snp.FRAMES
        snp.capture((directory / "frames").read_bytes(), len(frames), frames=frames)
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
            boot(stage, disk, name, tcg, recovered_from=sequence[index-1] if name == "recovery" else None)
            if hashlib.sha256(disk.read_bytes()).digest() != digest:
                raise RuntimeError(f"{name} changed the SATA image")
    print(f"PASS Q35 EFI release ({'TCG' if tcg else 'KVM'}), {len(sequence)} boots, "
          f"{len(STALLS)} external stops and fresh boots, unchanged SATA image")


if __name__ == "__main__":
    main()
