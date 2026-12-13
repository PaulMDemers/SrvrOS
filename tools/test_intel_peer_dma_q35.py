#!/usr/bin/env python3
"""Run the built peer DMA tables against a Q35 legacy IOMMU and three PCI requesters."""

import os
import pathlib
import socket
import struct
import subprocess
import sys
import tempfile
import time


VTD = 0xfed90000
ROOT = 0x1000000
ORIGINAL_ROOT = 0x1800000
PAGE = 4096
SOURCE = 0x1ff000
WRITE_ONLY = 0x280000
READ_WRITE = 0x282000
SCANOUT_TAIL = 0x45cb000
EDU_BUFFER = 0x40000
MARKER = 0x837201ec59a655a0
DENIED = 0x66a91bf113588253
PRIVATE_END = 0x201000
PRIVATE_MARKER = 0xe227ac923e905c53
RMRR = (0x8b800000, 0x8c001000, 0x8d081000, 0x8d64c000, 0x8ffff000)
MAILBOX = (0x8ad03000, 0x8ad04000, 0x8ad05000)
HDA = tuple(range(0xc1610000, 0xc1614000, PAGE))
DISPLAY_BARS = (0xb0000000, 0xbffff000, 0xc0000000, 0xc0800000, 0xc0fff000)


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

    def set_master(self, slot, enabled):
        self.command("outl", 0xcf8, 0x80000000 | (slot << 11) | 4)
        self.command("outw", 0xcfc, 6 if enabled else 2)
        assert bool(self.command("inw", 0xcfc) & 4) == enabled

    def edu(self, slot):
        config = 0x80000000 | (slot << 11)
        bar = 0xf0000000 + (slot - 0x14) * 0x100000
        self.command("outl", 0xcf8, config)
        assert self.command("inl", 0xcfc) == 0x11e81234
        self.command("outl", 0xcf8, config | 0x10)
        self.command("outl", 0xcfc, bar)
        self.set_master(slot, True)
        assert self.command("readl", bar) & 0xffff == 0x00ed
        return bar

    def shared_memory_bar(self, slot, address):
        config = 0x80000000 | (slot << 11)
        self.command("outl", 0xcf8, config)
        assert self.command("inl", 0xcfc) == 0x11101af4
        self.command("outl", 0xcf8, config | 0x18)
        self.command("outl", 0xcfc, address)
        self.command("outl", 0xcf8, config | 0x1c)
        self.command("outl", 0xcfc, 0)
        self.set_master(slot, False)

    def dma(self, edu, address, write=False):
        source, target = (EDU_BUFFER, address) if write else (address, EDU_BUFFER)
        self.command("writeq", edu + 0x80, source)
        self.command("writeq", edu + 0x88, target)
        self.command("writeq", edu + 0x90, 8)
        self.command("writeq", edu + 0x98, 3 if write else 1)
        wait_for(lambda: not self.command("readq", edu + 0x98) & 1, "EDU DMA did not complete")


class Controller:
    def __init__(self, qtest, process):
        self.qtest = qtest
        self.process = process
        ecap = qtest.command("readq", VTD + 0x10)
        self.iotlb_high = ((ecap >> 8) & 0x3ff) * 16 + 12

    def respond(self, value):
        self.process.stdin.write(f"{value}\n")
        self.process.stdin.flush()

    def step(self, action, writes, success=True):
        self.respond(action)
        # Substitute the Air capability identity in the test transport.
        # Q35 itself executes and acknowledges all commands and DMA traffic.
        identity = {0x8: 0x20660462, 0xc: 0x00d2008c, 0x10: 0x00f010da, 0x14: 0}
        reads = {}
        for line in self.process.stdout:
            operation, *values = line.split()
            if operation == "done":
                result, stage, observed = map(int, values)
                assert bool(result) == success and observed == writes, (action, result, stage, observed, reads)
                return
            offset = int(values[0], 16)
            relative = self.iotlb_high if offset == 0x10c else offset
            if operation == "read":
                value = identity[offset] if offset in identity else self.qtest.command("readl", VTD + relative)
                reads[hex(offset)] = hex(value)
                self.respond(hex(value))
            elif operation == "write":
                assert offset in (0x18, 0x20, 0x24, 0x2c, 0x10c)
                self.qtest.command("writel", VTD + relative, int(values[1], 16))
                self.respond(1)
            else:
                raise RuntimeError(f"Unexpected VT-d controller operation {operation}")
        raise RuntimeError(f"VT-d controller stopped during {action}")


def prepare_root(qtest, image):
    for offset in range(0, len(image), PAGE):
        qtest.command("write", ROOT + offset, PAGE, "0x" + image[offset:offset + PAGE].hex())
    qtest.command("writeq", VTD + 0x20, ORIGINAL_ROOT)
    qtest.command("writel", VTD + 0x18, 0x41000000)  # Clone the disabled boot latch state.
    assert qtest.command("readl", VTD + 0x1c) == 0x41000000


def qualify_io_decode(qtest):
    config = 0x80000000 | (0x12 << 11)
    mmio, port = 0xf0400000, 0x3000
    qtest.command("outl", 0xcf8, config | 0x10)
    qtest.command("outl", 0xcfc, mmio)
    qtest.command("outl", 0xcf8, config | 0x14)
    qtest.command("outl", 0xcfc, port | 1)
    assert qtest.command("inl", 0xcfc) == port | 1
    qtest.command("outl", 0xcf8, config | 4)
    qtest.command("outw", 0xcfc, 7)
    assert qtest.command("inw", 0xcfc) == 7
    qtest.command("outb", port, 0)
    assert qtest.command("inb", port + 1) == qtest.command("readb", mmio + 1) == 1

    qtest.command("outw", 0xcfc, 2)
    assert qtest.command("inw", 0xcfc) == 2
    assert qtest.command("inb", port + 1) == 0xff
    qtest.command("outb", port, 0xff)
    assert qtest.command("readb", mmio + 1) == 1

    qtest.command("outw", 0xcfc, 7)
    assert qtest.command("inw", 0xcfc) == 7
    assert qtest.command("inb", port + 1) == 1
    qtest.command("outl", 0xcf8, config | 0x14)
    assert qtest.command("inl", 0xcfc) == port | 1


def qualify(qtest, image, process, deny_all):
    slots = range(0x14, 0x17)
    owner, second, unowned = [qtest.edu(slot) for slot in slots]
    qtest.command("writeq", SOURCE, MARKER)
    for edu in (owner, second, unowned):
        qtest.dma(edu, SOURCE)
    for slot in slots:
        qtest.set_master(slot, False)
    prepare_root(qtest, image)
    controller = Controller(qtest, process)
    controller.step("enable", 6)
    for slot in slots:
        qtest.set_master(slot, True)

    denied = [(owner, SOURCE), (owner, WRITE_ONLY), (second, READ_WRITE),
              (unowned, READ_WRITE), (owner, SCANOUT_TAIL), (owner, ROOT + len(image))]
    if deny_all:
        denied.extend(((owner, READ_WRITE), (second, WRITE_ONLY)))
    else:
        qtest.dma(owner, SOURCE)
        qtest.dma(owner, READ_WRITE, write=True)
        assert qtest.command("readq", READ_WRITE) == MARKER
        qtest.dma(second, WRITE_ONLY, write=True)
        assert qtest.command("readq", WRITE_ONLY) == MARKER

    for edu, target in denied:
        qtest.command("writeq", target, DENIED)
        qtest.dma(edu, target, write=True)
        assert qtest.command("readq", target) == DENIED

    if not deny_all:
        qtest.dma(owner, SCANOUT_TAIL)
        qtest.dma(owner, READ_WRITE, write=True)
        assert qtest.command("readq", READ_WRITE) != DENIED
    assert qtest.command("readl", VTD + 0x34) & 2  # Primary pending fault.
    controller.step("verify", 6)

    for slot in slots:
        qtest.set_master(slot, False)
    controller.step("restore", 13)
    assert qtest.command("readl", VTD + 0x1c) == 0x41000000
    assert qtest.command("readq", VTD + 0x20) == ORIGINAL_ROOT
    qtest.set_master(0x16, True)
    qtest.dma(unowned, SCANOUT_TAIL, write=True)
    assert qtest.command("readq", SCANOUT_TAIL) == MARKER


def qualify_identity(qtest, image, process, private_end=PRIVATE_END, display_bars=False, fenced=False, proxy=False, mailbox=False):
    cap = qtest.command("readq", VTD + 8)
    assert cap & (3 << 34) == (3 << 34)
    devices = [qtest.edu(slot) for slot in range(0x14, 0x17)]
    prepare_root(qtest, image)
    witness = 0xc82000
    holes = sorted({SOURCE, (SOURCE + private_end) // 2 & ~(PAGE - 1), private_end - PAGE})
    # The final arena page becomes a live CPU page table during the Air
    # drain. Prove access on both sides and denial for all three peers.
    split_pt = ROOT + 15 * PAGE
    seed = mailbox and private_end in (SOURCE + 19 * PAGE, SOURCE + 51 * PAGE)
    if seed:
        # The seed root can use all 16 pages. Test the saved root and
        # interrupt page as RAM witnesses while translation is enabled.
        holes = list(range(SOURCE, private_end, PAGE))
        holes.extend((ORIGINAL_ROOT, ORIGINAL_ROOT + PAGE))
        for base in (0x8f041000, 0xb3040000):
            holes.extend(base + i * PAGE for i in range(26) if i not in (2, 3))
    elif mailbox:
        assert len(image) <= 15 * PAGE
        holes.append(split_pt)
        qtest.command("writeq", split_pt, MARKER)
        qtest.dma(devices[0], split_pt)
        qtest.dma(devices[0], witness, write=True)
        assert qtest.command("readq", witness) == MARKER
    if display_bars:
        # Use RAM-backed PCI BARs as peer destinations at the Air addresses.
        qtest.shared_memory_bar(0x10, 0xb0000000)
        qtest.shared_memory_bar(0x11, 0xc0000000)
        qtest.command("writeq", SOURCE, MARKER)
        qtest.dma(devices[0], SOURCE)
        for target in DISPLAY_BARS + (RMRR if fenced else ()) + (HDA if proxy else ()) + (MAILBOX if mailbox else ()):
            qtest.command("writeq", target, DENIED)
            qtest.dma(devices[0], target, write=True)
            assert qtest.command("readq", target) == MARKER
        holes.extend(DISPLAY_BARS)
        if proxy:
            holes.extend(HDA)
        if mailbox:
            holes.extend(MAILBOX)
            if private_end == SOURCE + 1516 * PAGE:
                render = SOURCE + 1484 * PAGE
                holes.extend(render + page * PAGE for page in range(32) if render + page * PAGE not in holes)
                holes.append(render + 5 * PAGE + 256)
            else:
                holes.extend((SOURCE + 4 * PAGE, SOURCE + 5 * PAGE + 256))
        if fenced:
            holes.extend(RMRR)
    for hole in holes:
        qtest.command("writeq", hole, PRIVATE_MARKER)
    qtest.command("writeq", private_end, MARKER)
    for edu in devices:
        qtest.dma(edu, SOURCE)
        qtest.dma(edu, witness, write=True)
        assert qtest.command("readq", witness) == PRIVATE_MARKER

    # Leave Bus Master Enable set throughout both root transitions. Normal
    # device operations are preserved on both sides of the private hole.
    controller = Controller(qtest, process)
    irta = qtest.command("readq", VTD + 0xb8)
    controller.step("identity", 6)
    assert qtest.command("readq", VTD + 0xb8) == irta
    if display_bars:
        qualify_io_decode(qtest)
    for edu in devices:
        for neighbor in (SOURCE - PAGE, private_end) + ((0x8b7ff000, 0x90000000) if fenced else ()) + ((0xc160f000, 0xc1614000) if proxy else ()) + ((0x8ad02000, 0x8ad06000) if mailbox else ()):
            qtest.command("writeq", neighbor, MARKER)
            qtest.dma(edu, neighbor)
            qtest.dma(edu, witness, write=True)
            assert qtest.command("readq", witness) == MARKER
    assert not qtest.command("readl", VTD + 0x34)
    prepared = seed or (mailbox and private_end == SOURCE + 1516 * PAGE)
    if mailbox:
        controller.step("memory", 7)
        for edu in devices:
            qtest.dma(edu, private_end)
            qtest.dma(edu, witness, write=True)
            assert qtest.command("readq", witness) == MARKER
        controller.step("commands", 8)
        if prepared:
            for edu in devices:
                qtest.dma(edu, private_end)
                qtest.dma(edu, witness, write=True)
            controller.step("render", 9)
            assert qtest.command("readq", witness) == MARKER
            controller.step("render", 9, success=False)
        assert qtest.command("readq", VTD + 0x20) == ROOT
        assert qtest.command("readq", VTD + 0xb8) == irta
        assert not qtest.command("readl", VTD + 0x34)
    root_word = qtest.command("readq", ROOT)
    for edu in devices:
        for hole in holes:
            qtest.dma(edu, hole, write=True)
            assert qtest.command("readq", hole) == PRIVATE_MARKER
            qtest.dma(edu, hole)
            qtest.dma(edu, witness, write=True)
            assert qtest.command("readq", witness) != PRIVATE_MARKER
        qtest.dma(edu, private_end)
        qtest.dma(edu, ROOT, write=True)
        assert qtest.command("readq", ROOT) == root_word
    assert qtest.command("readl", VTD + 0x34) & 2
    controller.step("verify", 9 if prepared else 8 if mailbox else 6)
    controller.step("restore", 16 if prepared else 15 if mailbox else 13)
    assert qtest.command("readl", VTD + 0x1c) == 0x41000000
    assert qtest.command("readq", VTD + 0x20) == ORIGINAL_ROOT
    assert qtest.command("readq", VTD + 0xb8) == irta
    for edu in devices:
        qtest.dma(edu, SOURCE)
        qtest.dma(edu, witness, write=True)
        assert qtest.command("readq", witness) == PRIVATE_MARKER
    if mailbox and not seed:
        qtest.command("writeq", split_pt, DENIED)
        qtest.dma(devices[0], split_pt, write=True)
        assert qtest.command("readq", split_pt) == PRIVATE_MARKER
    if display_bars:
        qtest.dma(devices[0], SOURCE)
        for target in DISPLAY_BARS + (RMRR if fenced else ()) + (HDA if proxy else ()) + (MAILBOX if mailbox else ()):
            qtest.command("writeq", target, DENIED)
            qtest.dma(devices[0], target, write=True)
            assert qtest.command("readq", target) == PRIVATE_MARKER


def run(image, control, qualify_image, display_bars=False, fenced=False, proxy=False, mailbox=False):
    with tempfile.TemporaryDirectory(prefix="sr-vtd-") as tmp:
        path = pathlib.Path(tmp)
        bios = path / "halt.bin"
        # Reset vector: CLI; HLT; JMP HLT. Keep QEMU timers running without
        # letting firmware touch the test's PCI or remapping registers.
        bios.write_bytes(bytes(65520) + b"\xfa\xf4\xeb\xfd" + bytes(12))
        server = path / "qtest.sock"
        peers = [
            "-object", "memory-backend-memfd,id=aperture,size=256M,share=on",
            "-device", "ivshmem-plain,addr=0x10,memdev=aperture",
            "-object", f"memory-backend-memfd,id=registers,size={32 if proxy else 16}M,share=on",
            "-device", "ivshmem-plain,addr=0x11,memdev=registers",
            "-device", "pci-testdev,addr=0x12",
        ] if display_bars else []
        with (path / "qemu.log").open("w+") as log, subprocess.Popen([
            os.environ.get("QEMU", "qemu-system-x86_64"), "-machine", "q35,accel=tcg",
            "-m", "2432" if fenced else "128", "-bios", str(bios), "-nodefaults", "-display", "none",
            "-qtest", f"unix:{server},server=on,wait=off", "-qtest-log", os.devnull,
            "-device", "intel-iommu,aw-bits=48", "-device", "edu,addr=0x14,dma_mask=0xffffffff",
            "-device", "edu,addr=0x15,dma_mask=0xffffffff", "-device", "edu,addr=0x16,dma_mask=0xffffffff",
            *peers,
        ], stdout=log, stderr=log) as qemu:
            try:
                with socket.socket(socket.AF_UNIX) as channel:
                    channel.settimeout(3)
                    wait_for(lambda: connect(channel, server), "qtest socket unavailable")
                    with channel.makefile("rwb") as stream, subprocess.Popen(
                        [control, "--qemu-control"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                    ) as controller:
                        try:
                            qualify_image(Qtest(stream), image, controller)
                        finally:
                            controller.stdin.close()
                            assert controller.wait(timeout=3) == 0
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


def main():
    fixtures = (
        ("--qemu-image", lambda q, image, ctrl: qualify(q, image, ctrl, False)),
        ("--qemu-deny-image", lambda q, image, ctrl: qualify(q, image, ctrl, True)),
        ("--qemu-identity-image", qualify_identity),
        ("--qemu-scanout-image", lambda q, image, ctrl: qualify_identity(q, image, ctrl, SOURCE + 1484 * PAGE)),
    )
    for option, qualify_image in fixtures:
        run(subprocess.check_output([sys.argv[1], option]), sys.argv[2], qualify_image)
    image = subprocess.check_output([sys.argv[1], "--qemu-display-identity-image"])
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 1484 * PAGE, display_bars=True), display_bars=True)
    from intel_edp_peer_dma import fenced_identity
    image = subprocess.check_output([sys.argv[1], "--qemu-fenced-identity-image"])
    digest = 14695981039346656037
    for word, in struct.iter_unpack('<Q', image):
        digest = ((digest ^ word) * 1099511628211) & 0xffffffffffffffff
    assert fenced_identity(ROOT, SOURCE) == (len(image) // PAGE, digest)
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 1484 * PAGE, display_bars=True, fenced=True), display_bars=True, fenced=True)
    image = subprocess.check_output([sys.argv[1], "--qemu-proxy-identity-image"])
    digest = 14695981039346656037
    for word, in struct.iter_unpack('<Q', image):
        digest = ((digest ^ word) * 1099511628211) & 0xffffffffffffffff
    assert fenced_identity(ROOT, SOURCE, proxy=True) == (len(image) // PAGE, digest)
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 1484 * PAGE, display_bars=True, fenced=True, proxy=True), display_bars=True, fenced=True, proxy=True)
    image = subprocess.check_output([sys.argv[1], "--qemu-mailbox-identity-image"])
    digest = 14695981039346656037
    for word, in struct.iter_unpack('<Q', image):
        digest = ((digest ^ word) * 1099511628211) & 0xffffffffffffffff
    assert fenced_identity(ROOT, SOURCE, proxy=True, mailbox=True) == (len(image) // PAGE, digest)
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 1484 * PAGE, display_bars=True, fenced=True, proxy=True, mailbox=True), display_bars=True, fenced=True, proxy=True, mailbox=True)
    image = subprocess.check_output([sys.argv[1], "--qemu-render-identity-image"])
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 1516 * PAGE, display_bars=True, fenced=True, proxy=True, mailbox=True),
        display_bars=True, fenced=True, proxy=True, mailbox=True)
    image = subprocess.check_output([sys.argv[1], "--qemu-seed-image"])
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 19 * PAGE, display_bars=True, fenced=True, proxy=True, mailbox=True),
        display_bars=True, fenced=True, proxy=True, mailbox=True)
    image = subprocess.check_output([sys.argv[1], "--qemu-fresh-image"])
    run(image, sys.argv[2], lambda q, data, ctrl: qualify_identity(
        q, data, ctrl, SOURCE + 51 * PAGE, display_bars=True, fenced=True, proxy=True, mailbox=True),
        display_bars=True, fenced=True, proxy=True, mailbox=True)
    print("intel-peer-dma-q35: PASS fresh 51 pages, seed command pages, private render image, OpRegion, display HDA, fenced scanout RMRR, confined, deny-all and identity roots, graphics BAR denial, I/O decode and restoration")


if __name__ == "__main__":
    main()
