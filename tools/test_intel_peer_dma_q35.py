#!/usr/bin/env python3
"""Run the built peer DMA tables against a Q35 legacy IOMMU and three PCI requesters."""

import os
import pathlib
import socket
import subprocess
import sys
import tempfile
import time


VTD = 0xfed90000
ROOT = 0x1000000
PAGE = 4096
SOURCE = 0x1ff000
WRITE_ONLY = 0x280000
READ_WRITE = 0x282000
SCANOUT_TAIL = 0x45cb000
EDU_BUFFER = 0x40000
MARKER = 0x837201ec59a655a0
DENIED = 0x66a91bf113588253


def wait_for(condition, description):
    deadline = time.monotonic() + 3
    while not condition():
        if time.monotonic() >= deadline:
            raise RuntimeError(description)
        time.sleep(0.005)


def connect(channel, path):
    try:
        channel.connect(str(path))
        return True
    except (FileNotFoundError, ConnectionRefusedError):
        return False


class Qtest:
    def __init__(self, stream):
        self.stream = stream

    def command(self, opcode, *values):
        args = " ".join(hex(value) if isinstance(value, int) else value for value in values)
        self.stream.write(f"{opcode} {args}\n".encode())
        self.stream.flush()
        while True:
            reply = self.stream.readline().decode().strip()
            if not reply.startswith("IRQ "):
                break
        if reply == "OK":
            return None
        if reply.startswith("OK "):
            return int(reply[3:], 16)
        raise RuntimeError(f"qtest {opcode} {args}: {reply}")

    def edu(self, slot):
        config = 0x80000000 | (slot << 11)
        bar = 0xf0000000 + (slot - 0x14) * 0x100000
        self.command("outl", 0xcf8, config)
        assert self.command("inl", 0xcfc) == 0x11e81234
        self.command("outl", 0xcf8, config | 0x10)
        self.command("outl", 0xcfc, bar)
        self.command("outl", 0xcf8, config | 4)
        self.command("outw", 0xcfc, 6)
        assert self.command("readl", bar) & 0xffff == 0x00ed
        return bar

    def dma(self, edu, address, write=False):
        source, target = (EDU_BUFFER, address) if write else (address, EDU_BUFFER)
        self.command("writeq", edu + 0x80, source)
        self.command("writeq", edu + 0x88, target)
        self.command("writeq", edu + 0x90, 8)
        self.command("writeq", edu + 0x98, 3 if write else 1)
        wait_for(lambda: not self.command("readq", edu + 0x98) & 1, "EDU DMA did not complete")


def qualify(qtest, image):
    owner, second, unowned = [qtest.edu(slot) for slot in range(0x14, 0x17)]
    qtest.command("writeq", SOURCE, MARKER)
    for edu in (second, unowned):
        qtest.dma(edu, SOURCE)

    for offset in range(0, len(image), PAGE):
        qtest.command("write", ROOT + offset, PAGE, "0x" + image[offset:offset + PAGE].hex())
    qtest.command("writeq", VTD + 0x20, ROOT)
    qtest.command("writel", VTD + 0x18, 1 << 30)
    wait_for(lambda: qtest.command("readl", VTD + 0x1c) & (1 << 30), "root table did not latch")
    qtest.command("writel", VTD + 0x18, 1 << 31)
    wait_for(lambda: qtest.command("readl", VTD + 0x1c) & (1 << 31), "translation did not enable")

    qtest.dma(owner, SOURCE)
    qtest.dma(owner, READ_WRITE, write=True)
    assert qtest.command("readq", READ_WRITE) == MARKER
    qtest.dma(second, WRITE_ONLY, write=True)
    assert qtest.command("readq", WRITE_ONLY) == MARKER

    for edu, target in ((owner, SOURCE), (owner, WRITE_ONLY), (second, READ_WRITE),
                        (unowned, READ_WRITE), (owner, SCANOUT_TAIL), (owner, ROOT + len(image))):
        qtest.command("writeq", target, DENIED)
        qtest.dma(edu, target, write=True)
        assert qtest.command("readq", target) == DENIED

    qtest.dma(owner, SCANOUT_TAIL)
    qtest.dma(owner, READ_WRITE, write=True)
    assert qtest.command("readq", READ_WRITE) != DENIED
    assert qtest.command("readl", VTD + 0x34) & 2  # Primary pending fault.


def main():
    image = subprocess.check_output([sys.argv[1], "--qemu-image"])
    with tempfile.TemporaryDirectory(prefix="sr-vtd-") as tmp:
        path = pathlib.Path(tmp)
        bios = path / "halt.bin"
        # Reset vector: CLI; HLT; JMP HLT. Keep QEMU timers running without
        # letting firmware touch the test's PCI or remapping registers.
        bios.write_bytes(bytes(65520) + b"\xfa\xf4\xeb\xfd" + bytes(12))
        server = path / "qtest.sock"
        with (path / "qemu.log").open("w+") as log, subprocess.Popen([
            os.environ.get("QEMU", "qemu-system-x86_64"), "-machine", "q35,accel=tcg",
            "-m", "128", "-bios", str(bios), "-nodefaults", "-display", "none",
            "-qtest", f"unix:{server},server=on,wait=off", "-qtest-log", os.devnull,
            "-device", "intel-iommu,aw-bits=48", "-device", "edu,addr=0x14",
            "-device", "edu,addr=0x15", "-device", "edu,addr=0x16",
        ], stdout=log, stderr=log) as qemu:
            try:
                with socket.socket(socket.AF_UNIX) as channel:
                    channel.settimeout(3)
                    wait_for(lambda: connect(channel, server), "qtest socket unavailable")
                    with channel.makefile("rwb") as stream:
                        qualify(Qtest(stream), image)
            except Exception:
                log.seek(0)
                print(log.read(), file=sys.stderr)
                raise
            finally:
                qemu.terminate()
                try:
                    qemu.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    qemu.kill()
                    qemu.wait()
    print("intel-peer-dma-q35: PASS allowed EDU transfers, refused peer and private backing access")


if __name__ == "__main__":
    main()
