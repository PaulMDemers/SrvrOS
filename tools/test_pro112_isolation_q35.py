"""Drive the freestanding owner on a disposable Q35. No assigned devices."""
import json
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time

from test_intel_peer_dma_q35 import (DENIED, MARKER, PAGE, Qtest, ROOT, VTD, connect,
                                     wait_for)

PORT, CARD, BAR = 0xe2, 0x200, 0xf0000000
RAM, PEER, OTHER = 0x200000, 0xd0000000, 0xe0000000
USB, XBAR = 0xa0, 0xc0000000
CMD, EVT, DATA = 0x400000, 0x401000, 0x1800000
COMPAT, REMAP = 0xfee00000, 0xfee00010


class Witness(Qtest):
    """Observe the only external writer. Firmware starts with interrupts off.

    Allow PCI address selection, test stimuli and the exact USB and
    retirement write sequence. Latch any other write before forwarding
    it, even a brief change. Negative controls deliberately break this.
    """
    usb = False
    sealed = False
    lost = False
    stimuli = 0
    plan = None
    selector = None
    handoff = False

    def command(self, opcode, *args):
        if self.sealed:
            if opcode in ("read", "readl", "readq", "inw", "inl"):
                pass
            elif opcode == "outl" and args[0] == 0xcf8:
                self.selector = args[1]
            elif self.plan and self.plan[0] == (opcode, *args):
                self.plan.pop(0)
                if opcode == "outw":
                    dev, msi = (CARD, 0x40) if self.handoff else (USB, 0x70)
                    if self.selector != 0x80000000 | dev << 8 | (msi if args[0] == 0xcfe else 4):
                        self.lost = True
            elif self.handoff:
                self.lost = True
            elif self.usb and opcode == "writel" and args == (XBAR+0x2000, 0):
                self.stimuli += 1
            elif ((opcode == "writel" and args[0] in
                   (BAR+0x60, BAR+0x64, OTHER+0x60, OTHER+0x64)) or
                  (opcode == "writeq" and args[0] in (BAR+0x80, BAR+0x88, BAR+0x90, BAR+0x98))):
                self.stimuli += 1
            else:
                self.lost = True
        return super().command(opcode, *args)


class Machine:
    pages = 4
    aw = 39
    dma_mask = 0xffffffff
    handoff_action = 3
    shared_storage = False
    sata = False

    def __init__(self, q, monitor, owner, image):
        self.q, self.c, self.monitor, self.owner = q, q.command, monitor, owner
        self.start = time.monotonic()
        assert len(image) == self.pages * PAGE
        self.images = [image, image[:3*PAGE] + bytes.fromhex("4e444951") + image[3*PAGE+4:]]
        self.writes = []
        assert "QMP" in json.loads(monitor.readline())
        self.qmp("qmp_capabilities")

    def qmp(self, command, **args):
        self.monitor.write((json.dumps({"execute": command, "arguments": args}) + "\n").encode())
        self.monitor.flush()
        return json.loads(self.monitor.readline())["return"]

    def info(self, name):
        return self.qmp("human-monitor-command", **{"command-line": "info " + name})

    def cfg(self, dev, offset, width="l", value=None):
        self.c("outl", 0xcf8, 0x80000000 | dev << 8 | (offset & ~3))
        port = 0xcfc + (offset & 3)
        if value is not None:
            self.c("out" + width, port, value)
        result = self.c("in" + width, port)
        if value is not None:
            assert result == value, (dev, offset, value, result)
        return result

    def setup(self):
        assert self.cfg(PORT, 0) == 0x000c1b36
        self.cfg(PORT, 0x18, "l", 0x020200)
        self.cfg(PORT, 0x20, "l", 0xf000f000)
        self.cfg(PORT, 4, "w", 6)
        assert self.cfg(CARD, 0) == 0x11e81234
        self.cfg(CARD, 0x10, "l", BAR)
        self.cfg(CARD, 4, "w", 6)
        assert self.c("readl", BAR) & 0xffff == 0xed
        assert self.cfg(CARD, 0x34, "b") == 0x40 and self.cfg(CARD, 0x40) == 0x800005
        # A second source keeps the shared IOAPIC input observable.
        assert self.cfg(0xe0, 0) == 0x11e81234
        self.cfg(0xe0, 0x10, "l", OTHER)
        self.cfg(0xe0, 4, "w", 2)
        self.q.shared_memory_bar(0x10, PEER)
        # Positive controls use the very same endpoint, route and destinations.
        self.c("writeq", RAM, MARKER)
        self.q.dma(BAR, RAM)
        self.c("writeq", RAM, DENIED)
        for address in (RAM, PEER, ROOT, ROOT+PAGE, ROOT+2*PAGE, ROOT+3*PAGE):
            self.c("writeq", address, DENIED)
            self.q.dma(BAR, address, write=True)
            assert self.c("readq", address) == MARKER
        self.intx(True, OTHER)
        self.intx(True)
        self.msi(COMPAT, 81, True)
        self.cfg(CARD, 4, "w", 0x402)
        self.cfg(PORT, 4, "w", 0x406)
        for address in (RAM, PEER):
            self.c("writeq", address, DENIED)
        for off in range(0, self.pages*PAGE, PAGE):
            self.c("write", ROOT+off, PAGE, "0x" + self.images[0][off:off+PAGE].hex())

    def intx(self, delivered, bar=BAR):
        def count():
            stats = self.info("irq").split("IRQ statistics for ioapic:")[1].split("IRQ statistics")[0]
            line = re.search(r"^\s*16:\s*(\d+)", stats, re.M)
            return int(line[1]) if line else 0

        before = count()
        self.c("writel", bar+0x60, 1)
        assert self.c("readl", bar+0x24) == 1
        assert count() == before + int(delivered)
        self.c("writel", bar+0x64, 1)
        assert not self.c("readl", bar+0x24)

    def pending(self, register="IRR"):
        entry = re.search(rf"^{register}[ \t]+([^\r\n]*)", self.info("lapic"), re.M)
        assert entry
        raw = entry[1].strip()
        if self.shared_storage:
            raw = raw.replace("145(level)", "145")
        if raw == "(none)":
            return set()
        assert re.fullmatch(r"\d+(?:\s+\d+)*", raw), raw
        return set(map(int, raw.split()))

    def msi(self, address, vector, delivered):
        self.cfg(CARD, 0x44, "l", address)
        self.cfg(CARD, 0x4c, "w", vector)
        self.cfg(CARD, 0x42, "w", 0x81)
        before = self.pending()
        assert vector not in before
        self.c("writel", BAR+0x60, 1)
        assert self.c("readl", BAR+0x24) == 1
        assert self.pending() == (before | {vector} if delivered else before)
        self.c("writel", BAR+0x64, 1)
        self.cfg(CARD, 0x42, "w", 0x80)

    def peer_ready(self, install):
        return True

    retired = False
    retirement_case = None
    aborted = False

    def guarded(self, install):
        return (not self.q.lost and self.cfg(CARD, 4, "w") == 0x402
                and self.cfg(CARD, 0x42, "w") == 0x80
                and self.cfg(PORT, 4, "w") == 0x406 and self.cfg(PORT, 0x18) == 0x020200
                and self.peer_ready(install))

    def abort_blocked_owner(self):
        # Withhold the reply to a completed store. No tick, poll or exit
        # from the controller can help it here. Only this parent has a
        # timeout and the VM remains alive with its original memory.
        try:
            self.owner.wait(timeout=0.1)
        except subprocess.TimeoutExpired:
            self.owner.kill()
            assert self.owner.wait(timeout=3) != 0
            assert not self.owner.stdout.read()
            self.aborted = True
            return
        raise AssertionError("controller exited without the outstanding reply")

    def stopped_peer(self):
        return self.stopped and self.peer_ready(False)

    def clear_entry(self, address):
        self.c("writeq", address, 0)

    def publish_retirement(self):
        self.c("writel", VTD+0x88, 128)

    def read_register(self, reg):
        return self.c("readl", VTD+reg)

    def step(self, install=False, expected=True, retire=False, *, epoch=0, cold_probe=False):
        def send(v):
            self.owner.stdin.write(f"{v:x}\n")
            self.owner.stdin.flush()

        if cold_probe:
            send(4)
        elif epoch:
            assert retire and not install
            send(self.handoff_action)
            self.owner.stdin.write(f"{epoch}\n")
            self.owner.stdin.flush()
        else:
            send(2 if retire else 0 if install else 1)
        for line in self.owner.stdout:
            op, *args = line.split()
            if op == "done":
                if cold_probe:
                    assert args == ["0", "1", "0"] and not self.writes
                    return
                if retire and expected:
                    self.retired = True
                state = (4 if self.retired else 3) if expected else 2
                assert list(map(int, args)) == [int(expected), state, len(self.writes)], line
                return
            reg, value = (int(s, 16) for s in args)
            if op == "guard":
                ok = self.guarded(install)
                send(1 + int((time.monotonic()-self.start)*1000) if ok else 0)
            elif op == "observe":
                assert epoch or self.retired
                if reg == 1 and self.retirement_case == "block-pending":
                    return self.abort_blocked_owner()
                send(self.observation(reg))
            elif op == "read":
                send(self.read_register(reg))
            elif op == "publish":
                assert self.aw == 48 and retire and self.stopped
                send(int(self.publish_tables()))
            elif op == "completion":
                assert self.aw == 48 and retire and self.stopped
                send(self.completion())
            elif op == "write":
                assert ((install and reg in (0x18, 0x20, 0x88, 0x90, 0xb8)) or
                        (retire and (reg, value) == (0x88, 128) and len(self.writes) == (0 if epoch else 9)))
                self.writes.append((reg, value))
                if retire:
                    self.publish_retirement()
                else:
                    self.c("writel", VTD+reg, value)
                if retire and self.retirement_case == "block-tail":
                    return self.abort_blocked_owner()
                send(int(not (retire and self.retirement_case == "lost-ack")))
            elif op == "stopped":
                assert retire or self.retired
                send(int(self.stopped_peer()))
            elif op == "clear":
                assert retire and self.stopped and not value
                if self.aw == 48:
                    self.stage_clear(reg)
                    send(1)
                    continue
                assert self.q.plan[0] == ("writeq", reg, 0)
                self.clear_entry(reg)
                if self.retirement_case == "block-clear" and reg == ROOT+(0xb000 if epoch else 0x4a00):
                    return self.abort_blocked_owner()
                send(int(self.c("readq", reg) == 0))
            elif op == "pages":
                assert reg == ROOT
                send(int(self.image() == self.images[value]))
            else:
                raise ValueError(line)
        raise RuntimeError("lost VT-d controller")

    def image(self):
        return b"".join(self.c("read", ROOT+i, PAGE).to_bytes(PAGE, "big")
                        for i in range(0, self.pages*PAGE, PAGE))

    def fault(self, reason, address, read=False, source=CARD, pasid=0):
        # No clearing or retries. Require the first fresh fault in this VM.
        assert self.c("readl", VTD+0x34) == 2
        observed = self.c("readq", VTD+0x220)
        assert observed == address, (hex(observed), hex(address))
        assert self.c("readq", VTD+0x228) == (1 << 63 | int(read) << 62 | pasid << 40 | reason << 32 | source)

    def qualify(self, case):
        self.setup()
        self.step(install=True)
        assert self.writes == [(0x20, ROOT), (0x18, 0x40000000), (0xb8, ROOT+PAGE+7),
                               (0x18, 0x01000000), (0x90, ROOT+2*PAGE), (0x18, 0x04000000),
                               (0x88, 64), (0x18, 0x06000000), (0x18, 0x86000000)]
        self.q.sealed = True
        self.step()
        self.intx(True, OTHER)
        self.intx(False)
        self.step()
        assert self.c("readl", VTD+0x34) == 0
        # Deliberate challenge outside the owner. End this VM after a single
        # loss of exclusion, even if the original PCI values are restored.
        if case == "held":
            # DMA engine runs to completion with BME clear. No destination
            # may change and the IOMMU must see no new translation attempt.
            for address in (RAM, PEER, ROOT, ROOT+PAGE, ROOT+2*PAGE, ROOT+3*PAGE):
                before = self.c("readq", address)
                self.q.dma(BAR, address, write=True)
                assert self.c("readq", address) == before
                self.step()
            self.intx(True, OTHER)
            self.intx(False)
            self.step()
            assert self.q.stimuli == 32 and not self.q.lost
            return
        if case == "transient":
            self.cfg(CARD, 4, "w", 0x406)
            self.cfg(CARD, 4, "w", 0x402)
        elif case == "tables":
            self.c("writeq", ROOT+PAGE, 1)
        elif case == "fence":
            self.cfg(CARD, 4, "w", 0x406)
        elif case == "compat-fenced":
            self.msi(COMPAT, 82, False)
        else:
            self.cfg(CARD, 4, "w", 0x406)
            if case == "compat":
                # QEMU 10.2 passes compatibility format even with IRES set.
                self.msi(COMPAT, 82, True)
            elif case == "remap":
                self.msi(REMAP, 83, False)
                self.fault(0x22, 0)
            else:
                address, read = case
                if address in (RAM, PEER):
                    self.c("writeq", address, DENIED)
                before = self.c("readq", address)
                self.q.dma(BAR, address, write=not read)
                self.fault(1, address, read)
                assert self.c("readq", address) == before
                assert self.image() == self.images[1]
            if case != "compat":
                self.cfg(CARD, 4, "w", 0x402)
        assert self.q.lost
        self.step(expected=False)
        self.cfg(CARD, 4, "w", 0x402)
        self.step(expected=False)
        assert self.c("readl", VTD+0x1c) == 0xc7000000
        assert len(self.writes) == 9


class UsbMachine(Machine):
    """One xHCI No Op with a source-checked interrupt, no attached USB device."""
    pages = 8

    def peer_ready(self, install):
        return (self.cfg(USB, 4, "w") == (0x402 if install else 0x406)
                and self.cfg(USB, 0x72, "w") == 0x89 and self.cfg(USB, 0x74) == REMAP
                and self.cfg(USB, 0x78) == 0 and self.cfg(USB, 0x7c, "w") == 0)

    def prepare_usb(self, case, base=DATA, msi=REMAP):
        assert self.cfg(USB, 0) == 0x000d1b36 and self.cfg(USB, 0x70) == 0x880005
        self.cfg(USB, 0x10, "l", XBAR | 4)
        self.cfg(USB, 4, "w", 0x402)
        self.cfg(USB, 0x74, "l", msi)
        self.cfg(USB, 0x7c, "w", 0)
        self.cfg(USB, 0x72, "w", 0x89)
        assert [self.c("readl", XBAR+i) for i in (0, 0x14, 0x18, 0x44)] == [0x1000040, 0x2000, 0x1000, 1]
        # Build one No Op TRB and a single 64-TRB event ring segment.
        command = bytearray(PAGE)
        struct.pack_into("<I", command, 12, 23 << 10 | 1)
        event = CMD if case == "reverse-write" else EVT
        struct.pack_into("<QI", command, 0x100, event, 64)
        self.c("write", base, PAGE, "0x" + command.hex())
        self.c("write", base+PAGE, PAGE, "0x" + bytes(PAGE).hex())
        return command, event

    def data(self):
        return b"".join(self.c("read", addr, PAGE).to_bytes(PAGE, "big") for addr in (DATA, DATA+PAGE))

    def start_usb(self, command, event, storage=False):
        self.step(install=True)
        assert self.c("readl", VTD+0x34) == 0 and len(self.writes) == 9
        self.run_usb(command, event, storage)

    def run_usb(self, command, event, storage):
        self.cfg(USB, 4, "w", 0x406)
        # CRCR, ERSTSZ, ERDP, ERSTBA, IMAN, Run + interrupts.
        self.c("writeq", XBAR+0x58, command | 1)
        if storage:
            self.c("writeq", XBAR+0x70, CMD+0x200)
            self.c("writel", XBAR+0x78, 1)
        self.c("writel", XBAR+0x1028, 1)
        self.c("writeq", XBAR+0x1038, event)
        self.c("writeq", XBAR+0x1030, CMD+0x100)
        self.c("writel", XBAR+0x1020, 2)
        self.c("writel", XBAR+0x40, 5)

    def qualify(self, case):
        self.setup()
        command, event = self.prepare_usb(case)
        self.start_usb(EVT if case == "reverse-read" else CMD, event)
        self.q.usb = self.q.sealed = True
        self.step()
        before = self.pending()
        assert 97 not in before and self.data() == command + bytes(PAGE)
        if case == "source":
            # Same address and data as USB. Require rejection for RID 0200
            # before a legitimate event can leave vector 97 pending.
            self.cfg(CARD, 4, "w", 0x406)
            self.msi(REMAP, 0, False)
            self.fault(0x26, 0)
            assert self.q.lost and self.pending() == before
            self.step(expected=False)
            return

        self.c("writel", XBAR+0x2000, 0)
        if case == "reverse-read":
            self.fault(6, EVT, True, USB, 0xffff)
            assert self.data() == command + bytes(PAGE)
            self.step(expected=False)
            return
        if case == "reverse-write":
            # QEMU 10.2 signals this vector even though the read-only
            # command page received no completion. No fault was logged.
            assert self.data() == command + bytes(PAGE)
            assert self.pending() == before | {97}
            assert self.c("readl", VTD+0x34) == 0 and self.image() == self.images[1]
            return
        completion = struct.pack("<QII", CMD, 1 << 24, 33 << 10 | 1)
        expected = command + completion.ljust(PAGE, b"\0")
        assert self.data() == expected and self.pending() == before | {97}
        self.intx(True, OTHER)
        self.intx(False)
        self.step()
        assert not self.q.lost and self.q.stimuli == 5
        if case == "usb":
            return
        address, read = case
        self.cfg(CARD, 4, "w", 0x406)
        self.q.dma(BAR, address, write=not read)
        self.fault(1, address, read)
        assert self.q.lost and self.data() == expected and self.image() == self.images[1]
        self.step(expected=False)


USB_CLEARS = (0x1000, 0x4a00, 0x1008, 0x4a08, 0x7000, 0x7008, 0x7010, 0x6010, 0x5000)
SECTOR = bytes((i*73+19) & 255 for i in range(512))
SECOND = bytes((i*29+83) & 255 for i in range(512))


class StorageMachine(UsbMachine):
    """Fixed QEMU SuperSpeed BOT disk. No physical USB or disk passthrough."""
    stopped = False

    def peer_ready(self, install):
        if not self.stopped:
            return super().peer_ready(install)
        return (self.cfg(USB, 4, "w") == 0x402 and self.cfg(USB, 0x72, "w") == 0x88
                and self.c("readl", XBAR+0x40) == 0 and self.c("readl", XBAR+0x44) & 1
                and self.c("readq", XBAR+0x1038) == EVT+160
                and not self.c("readl", XBAR+0x1020) & 3)

    def storage_commands(self, cmd, base):
        ports = [self.c("readl", XBAR+0x440+i*16) for i in range(8)]
        port, = [i+1 for i,v in enumerate(ports) if v & 1]
        assert ports[port-1] & 0x1c03 == 0x1003

        def trb(off, ptr, size, kind, flags=0):
            struct.pack_into("<QII", cmd, off, ptr, size, kind << 10 | flags | 1)

        # Enable, address and configure slot 1. DCBAA[1] points at
        # the only read/write mapping. EP0, bulk IN 1 and bulk OUT 2.
        trb(0, 0, 0, 9)
        trb(16, CMD+0x300, 0, 11, 1 << 24)
        trb(32, CMD+0x400, 0, 12, 1 << 24)
        struct.pack_into("<Q", cmd, 0x208, CMD+2*PAGE)
        for off, add, entries in ((0x300, 3, 1), (0x400, 0x19, 4)):
            struct.pack_into("<I", cmd, off+4, add)
            struct.pack_into("<II", cmd, off+32, entries << 27 | 4 << 20, port << 16)
        for off, ep, size, ring in ((0x340, 4, 512, 0x600), (0x480, 6, 1024, 0x700),
                                     (0x4a0, 2, 1024, 0x800)):
            struct.pack_into("<IQI", cmd, off+4, size << 16 | ep << 3 | 6, CMD+ring+1, size)
        # SET_CONFIGURATION(1), then TEST UNIT READY to consume the
        # initial check condition before READ(10) of LBA 1.
        trb(0x600, 0x10900, 8, 2, 64)
        trb(0x610, 0, 0, 4, 0x10020)
        struct.pack_into("<4sIIBBB16s", cmd, 0x900, b"USBC", 17, 512, 128, 0, 10,
                         bytes.fromhex("28000000000100000100"))
        struct.pack_into("<4sIIBBB16s", cmd, 0x940, b"USBC", 16, 0, 0, 0, 6, bytes(16))
        trb(0x800, CMD+0x940, 31, 1, 32)
        trb(0x810, CMD+0x900, 31, 1, 32)
        cmd[0x81c] &= ~1  # Publish READ only after receiving the first status.
        trb(0x700, EVT+0xa40, 13, 1, 32)
        trb(0x710, EVT+0x800, 512, 1, 32)
        cmd[0x71c] &= ~1
        trb(0x720, EVT+0xa00, 13, 1, 32)
        self.c("write", base, PAGE, "0x"+cmd.hex())
        self.c("write", base+2*PAGE, PAGE, "0x"+bytes(PAGE).hex())

    def qualify(self, case):
        if case in ("irq-service", "no-eoi"):
            wait_for(lambda: self.c("readl", 0x500) == 1, "IRQ witness did not start")
        self.setup()
        cmd, _ = self.prepare_usb(case)
        self.storage_commands(cmd, DATA)
        self.start_usb(CMD, EVT, storage=True)
        before = self.pending()
        assert 97 not in before
        ring = ("writel", XBAR+0x2000, 0)
        control, out_ep, in_ep = [("writel", XBAR+0x2004, ep) for ep in (1, 4, 3)]
        disable = 1 << 24 | 10 << 10 | 1
        self.q.plan = [
            ring, control, out_ep, in_ep, ("writel", DATA+0x81c, 0x421), out_ep,
            ("writel", DATA+0x71c, 0x421), in_ep, ("writel", DATA+60, disable), ring,
            ("writeq", XBAR+0x1038, EVT+160+8), ("writel", XBAR+0x1020, 1),
            ("writel", XBAR+0x40, 0), ("outw", 0xcfe, 0x88), ("outw", 0xcfc, 0x402)]
        self.q.sealed = True
        self.step()
        events = bytearray(PAGE)
        count = 0

        def complete(ep, *offsets):
            nonlocal count
            self.c("writel", XBAR+0x2000+4*bool(ep), ep)
            for offset in offsets:
                kind = 32 if ep else 33
                flags = 1 << 24 | ep << 16 | kind << 10 | 1
                struct.pack_into("<QII", events, count*16, CMD+offset, 1 << 24, flags)
                count += 1
            wait_for(lambda: self.c("readl", DATA+PAGE+count*16-4) & 1, "missing xHCI event")
            assert self.pending() == before | {97}
            self.step()
            return self.data() == cmd + events

        def publish(offset, value):
            struct.pack_into("<I", cmd, offset, value)
            self.c("writel", DATA+offset, value)

        assert complete(0, 0, 16, 32)
        assert complete(1, 0x610)
        assert complete(4, 0x800)
        struct.pack_into("<4sIIB", events, 0xa40, b"USBS", 16, 0, 1)
        assert complete(3, 0x700)
        publish(0x81c, 0x421)
        assert complete(4, 0x810)
        self.q.dma(BAR, EVT+0x800, write=True)
        assert self.data() == cmd + events
        self.step()
        publish(0x71c, 0x421)
        events[0x800:0xa00] = SECTOR
        struct.pack_into("<4sIIB", events, 0xa00, b"USBS", 17, 0, 0)
        valid = complete(3, 0x710, 0x720)
        if case == "wrong-sector":
            events[0x800:0xa00] = bytes(512)
            assert not valid and self.data() == cmd + events
            return
        assert valid
        if case == "early":
            self.step(retire=True, expected=False)
            assert self.image() == self.images[1] and len(self.writes) == 9
            self.step(expected=False)
            return
        publish(60, disable)
        assert complete(0, 48) and count == 10
        if case == "transient-stop":
            self.cfg(CARD, 4, "w", 0x406)
            self.cfg(CARD, 4, "w", 0x402)
            assert self.q.lost
            self.step(expected=False)
            return
        # Consume the event ring, disable interrupts and halt before
        # clearing MSI and bus mastering. Keep every mapping pinned.
        self.c("writeq", XBAR+0x1038, EVT+16*count+8)
        self.c("writel", XBAR+0x1020, 1)
        self.c("writel", XBAR+0x40, 0)
        wait_for(lambda: self.c("readl", XBAR+0x44) & 1, "xHCI did not halt")
        assert self.c("readq", XBAR+0x1038) == EVT+16*count
        assert not self.c("readl", XBAR+0x1020) & 3
        self.cfg(USB, 0x72, "w", 0x88)
        self.cfg(USB, 4, "w", 0x402)
        self.stopped = True
        assert not self.q.plan and not self.q.lost
        self.step()
        self.intx(True, OTHER)
        self.intx(False)
        self.q.dma(BAR, DATA+PAGE+0x800, write=True)
        assert self.data() == cmd + events and self.pending() == before | {97}
        self.step()
        self.retire(case, before | {97})

    def buffers(self):
        return self.data() + self.c("read", DATA+2*PAGE, PAGE).to_bytes(PAGE, "big")

    def retire(self, case, vectors):
        # Reconstruct both images independently, including unused words.
        revoked = bytearray(self.images[1])
        revoked[PAGE:2*PAGE] = bytes(PAGE)
        revoked[4*PAGE:] = bytes(4*PAGE)
        drained = bytearray(revoked)
        struct.pack_into("<I", drained, 0x3040, 0x51494452)
        self.images.extend([revoked, drained])
        original = self.buffers()
        self.q.plan = [("writeq", ROOT+offset, 0) for offset in USB_CLEARS]
        self.q.plan.append(("writel", VTD+0x88, 128))
        self.retirement_case = case
        self.step(retire=True, expected=case != "lost-ack")
        if case in ("block-clear", "block-tail"):
            assert self.aborted and not self.retired
            snapshot = bytearray(self.images[1])
            for offset in USB_CLEARS[:2]:
                struct.pack_into("<Q", snapshot, offset, 0)
            tail = 64 if case == "block-clear" else 128
            if tail == 128:
                snapshot = drained
            assert len(self.q.plan) == (8 if tail == 64 else 0)
            # Check from the surviving supervisor before VM destruction.
            # Even a fully drained image cannot authorize a restart.
            for _ in range(2):
                assert self.guarded(False) and self.image() == snapshot
                assert self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == tail
                assert self.c("readl", VTD+0x1c) == 0xc7000000
                assert self.c("readl", VTD+0x34) == 0
                assert self.buffers() == original and self.pending() == vectors
            return
        assert not self.q.lost and not self.q.plan and len(self.writes) == 10
        assert self.image() == drained and self.pending() == vectors
        assert self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == 128
        if case == "lost-ack":
            # Even a later exact completion cannot rehabilitate an ambiguous write.
            self.step(retire=True, expected=False)
            self.step(expected=False)
            return
        self.step()
        self.q.dma(BAR, EVT+0x800, write=True)
        self.intx(False)
        self.intx(True, OTHER)
        assert self.buffers() == original and self.pending() == vectors
        self.step()
        if case == "read":
            return
        if case in ("irq-service", "no-eoi"):
            assert vectors == {81, 97} and not self.pending("ISR")
            assert self.c("read", 0x504, 24) == 0
            # The separate ROM enables interrupts only after this gate
            # opens, records both in-service bits and sends EOI.
            gate = 2 if case == "no-eoi" else 1
            self.q.plan = [("writel", 0x518, gate)]
            self.c("writel", 0x518, gate)
            assert not self.q.plan
            if case == "no-eoi":
                wait_for(lambda: self.c("readl", 0x50c) == 1, "USB handler did not run")
                self.step()
                assert self.pending("ISR") == {97} and self.pending() == {81}
                assert self.c("readl", 0x508) == 2 and not self.c("readl", 0x514)
                assert self.buffers() == original
                return
            wait_for(lambda: self.c("readl", 0x514) == 1, "pending IRQs were not serviced")
            wait_for(lambda: not self.pending() and not self.pending("ISR"), "missing EOI")
            receipt = struct.pack("<6I", 1, 1, 1 << 1, 1, 1 << 17, 1)
            assert self.c("read", 0x500, 24).to_bytes(24, "big") == receipt
            self.step()
            vectors = set()
        # End the guarded interval in a fresh VM per challenge. Require a
        # new translation fault or a missing IRTE, not just unchanged bytes.
        if case == "retired-usb":
            self.cfg(USB, 4, "w", 0x406)
            self.c("writeq", XBAR+0x58, CMD | 1)
            self.c("writel", XBAR+0x40, 1)
            self.c("writel", XBAR+0x2000, 0)
            self.fault(2, CMD, True, USB)
        elif case in ("retired-msi", "irq-service"):
            self.cfg(CARD, 4, "w", 0x406)
            self.msi(REMAP, 0, False)
            self.fault(0x22, 0)
        else:
            assert case == "retired-dma"
            self.cfg(CARD, 4, "w", 0x406)
            self.q.dma(BAR, EVT, write=True)
            self.fault(1, EVT)
        assert self.q.lost and self.image() == drained
        assert self.buffers() == original and self.pending() == vectors
        if case == "irq-service":
            assert not self.pending("ISR") and self.c("read", 0x500, 24).to_bytes(24, "big") == receipt
        self.step(expected=False)


# EDU 00:06.0 shares the USB context page and IR table. The same two
# IOVAs map to different memory under domain 2. IRTE 1 selects vector 113.
LIVE, LBAR, LDATA = 0x30, 0xb0000000, 0x1900000
LIVE_MSI = REMAP + 32
EDU_BUF = 0x40000


class PeerDMA:
    """EDU transfers and guest receipts shared by the two live-peer fixtures."""

    def setup(self):
        wait_for(lambda: self.c("readl", 0x500) == 1, "missing interrupt ROM")
        super().setup()
        assert self.cfg(LIVE, 0) == 0x11e81234 and self.cfg(LIVE, 0x40) == 0x800005
        self.cfg(LIVE, 0x10, "l", LBAR)
        self.cfg(LIVE, 4, "w", 0x402)
        self.cfg(LIVE, 0x44, "l", LIVE_MSI)
        self.cfg(LIVE, 0x4c, "w", 0)
        self.source = bytes((i*37+11) & 255 for i in range(PAGE))
        self.target = bytearray(PAGE)
        self.c("write", LDATA, PAGE, "0x"+self.source.hex())
        self.c("write", LDATA+PAGE, PAGE, "0x"+self.target.hex())

    iova = 0

    def transfer(self, n):
        # Read into the EDU buffer, copy to a fresh offset and request
        # one completion interrupt on the write leg only.
        return [("writeq", LBAR+off, value) for src, dst, flags in
                ((self.iova+CMD+8*n, EDU_BUF, 1), (EDU_BUF, self.iova+EVT+8*n, 7))
                for off, value in ((0x80, src), (0x88, dst), (0x90, 8), (0x98, flags))] + [
                    ("writel", LBAR+0x64, 0x100)]

    def start_copy(self, n):
        assert self.c("readl", 0x520) == n and not self.c("readl", LBAR+0x24)
        assert not self.pending() and not self.pending("ISR")
        for i, op in enumerate(self.transfer(n)[:-1]):
            self.c(*op)
            if i == 3:
                wait_for(lambda: not self.c("readq", LBAR+0x98) & 1, "peer read stalled")

    def finish_copy(self, n):
        wait_for(lambda: not self.c("readq", LBAR+0x98) & 1, "peer write stalled")
        wait_for(lambda: self.c("readl", 0x520) == n+1, "missing peer interrupt")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "peer EOI missing")
        assert self.c("readl", LBAR+0x24) == 0x100
        self.c("writel", LBAR+0x64, 0x100)
        assert not self.c("readl", LBAR+0x24)
        self.target[8*n:8*n+8] = self.source[8*n:8*n+8]
        self.check_buffers(n+1)

    def check_buffers(self, count, challenged=False):
        assert self.c("read", LDATA, PAGE).to_bytes(PAGE, "big") == self.source
        assert self.c("read", LDATA+PAGE, PAGE).to_bytes(PAGE, "big") == self.target
        assert self.buffers() == self.protected_buffers
        receipt = struct.pack("<9I", 1, 1, 2, 1, 1 << 17, 1, 1, 1 << 17, count)
        assert self.c("read", 0x500, 36).to_bytes(36, "big") == receipt
        assert self.q.lost == challenged


class LiveMachine(PeerDMA, StorageMachine):
    pages = 11

    def start_usb(self, command, event, storage=False):
        super().start_usb(command, event, storage)
        self.cfg(LIVE, 0x42, "w", 0x81)
        self.cfg(LIVE, 4, "w", 0x406)

    def peer_ready(self, install):
        return (super().peer_ready(install)
                and self.cfg(LIVE, 4, "w") == (0x402 if install else 0x406)
                and self.cfg(LIVE, 0x42, "w") == (0x80 if install else 0x81)
                and self.cfg(LIVE, 0x44) == LIVE_MSI and self.cfg(LIVE, 0x48) == 0
                and self.cfg(LIVE, 0x4c, "w") == 0)

    def stopped_peer(self):
        # A halt bit does not suffice if an old completion changes memory.
        return super().stopped_peer() and self.buffers() == self.usb_snapshot

    def clear_entry(self, address):
        super().clear_entry(address)
        if address == ROOT+0x4a00:
            # Both present bits are clear, but no invalidation yet.
            self.intx(False)
            self.intx(True, OTHER)
            self.start_copy(1)
            self.finish_copy(1)

    def publish_retirement(self):
        self.start_copy(2)
        assert self.c("readq", LBAR+0x98) & 1
        super().publish_retirement()
        # Require the peer still busy with the new wait already visible.
        assert self.c("readl", ROOT+0x3040) == 0x51494452
        assert self.c("readq", LBAR+0x98) & 1
        self.finish_copy(2)
        if self.retirement_case == "late-event":
            # Explicit synthetic late USB event. Permit only this test
            # write so it is the buffer comparison that must reject it.
            self.c("writel", DATA+PAGE+10*16+12, 0x01038001)

    def retire(self, case, vectors):
        self.usb_snapshot = self.protected_buffers = self.buffers()
        assert vectors == {81, 97} and self.c("read", 0x504, 32) == 0
        revoked = bytearray(self.images[1])
        for off, size in ((0x1000, 16), (0x4a00, 16), (0x5000, 3*PAGE)):
            revoked[off:off+size] = bytes(size)
        drained = bytearray(revoked)
        struct.pack_into("<I", drained, 0x3040, 0x51494452)
        self.images.extend([revoked, drained])
        clears = [("writeq", ROOT+offset, 0) for offset in USB_CLEARS]
        self.q.plan = ([("writel", 0x518, 1)] + self.transfer(0) +
                       clears[:2] + self.transfer(1))
        if case != "block-clear":
            self.q.plan += (clears[2:] + self.transfer(2)[:-1] +
                            [("writel", VTD+0x88, 128), self.transfer(2)[-1]])
        if case == "late-event":
            self.q.plan.append(("writel", DATA+PAGE+10*16+12, 0x01038001))
        self.q.plan += self.transfer(2 if case == "block-clear" else 3)
        self.c("writel", 0x518, 1)
        wait_for(lambda: self.c("readl", 0x514) == 1, "pre-retirement IRQ missing")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "USB EOI missing")
        self.start_copy(0)
        self.finish_copy(0)
        self.step()
        self.retirement_case = case
        failed = case in ("lost-ack", "late-event", "block-clear", "block-tail")
        self.step(retire=True, expected=not failed)
        if failed:
            self.check_retention(case, drained)
            return
        assert self.image() == drained and self.retired
        self.start_copy(3)
        self.finish_copy(3)
        self.intx(True, OTHER)
        self.intx(False)
        assert not self.q.plan
        self.step()
        if case != "live":
            self.challenge(case, drained)

    def check_retention(self, case, drained):
        # The supervisor never restarts the old owner. An independent
        # peer can still run even if only the two present words cleared.
        assert not self.retired and self.aborted == case.startswith("block-")
        count, tail = 3, 128
        snapshot = drained
        if case == "block-clear":
            count, tail = 2, 64
            snapshot = bytearray(self.images[1])
            for off in USB_CLEARS[:2]:
                struct.pack_into("<Q", snapshot, off, 0)
        if case == "late-event":
            changed = bytearray(self.usb_snapshot)
            struct.pack_into("<I", changed, PAGE+10*16+12, 0x01038001)
            assert self.buffers() == changed and not self.stopped_peer()
            # Preserve the anomalous bytes for the supervisor checks.
            self.protected_buffers = changed
        if not self.aborted:
            self.step(retire=True, expected=False)
            self.step(expected=False)
        for n in (count, count+1):
            assert self.guarded(False) and self.image() == snapshot
            assert self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == tail
            assert self.c("readl", VTD+0x1c) == 0xc7000000 and not self.c("readl", VTD+0x34)
            self.check_buffers(n)
            if n == count:
                self.start_copy(count)
                self.finish_copy(count)
        assert not self.q.plan

    def challenge(self, case, drained):
        # Deliberately end the protected interval, once per VM. Require
        # a new fault naming the right source, with no extra guest IRQ.
        if case == "usb-fetch":
            self.cfg(USB, 4, "w", 0x406)
            self.c("writeq", XBAR+0x58, CMD | 1)
            self.c("writel", XBAR+0x40, 1)
            self.c("writel", XBAR+0x2000, 0)
            self.fault(2, CMD, True, USB)
        elif case == "peer-overrun":
            self.q.dma(LBAR, EVT+PAGE, write=True)
            self.fault(5, EVT+PAGE, False, LIVE, 0xffff)
        else:
            self.cfg(CARD, 4, "w", 0x406)
            if case in ("usb-route", "peer-route"):
                self.msi(REMAP if case == "usb-route" else LIVE_MSI, 0, False)
                # Q35 puts the IRTE index in bits 63:48 of the low word.
                if case == "usb-route":
                    self.fault(0x22, 0)
                else:
                    self.fault(0x26, 1 << 48)
            else:
                assert case == "peer-dma"
                self.q.dma(BAR, LDATA+PAGE, write=True)
                self.fault(1, LDATA+PAGE)
        assert self.q.lost and self.image() == drained
        assert not self.pending() and not self.pending("ISR")
        self.check_buffers(4, challenged=True)
        self.step(expected=False)


def live_image(controller):
    # Rebuild every difference from the separately validated USB image.
    img = subprocess.check_output([controller, "--live-pages"])
    expected = bytearray(subprocess.check_output([controller, "--storage-pages"]) + bytes(3*PAGE))
    for off, value in ((0x1010, 0x710001), (0x1018, 0x40030),
                       (0x2040, 0xa000010031), (0x2050, 0x100e2), (0x2060, 0x14),
                       (0x4300, ROOT+0x8001), (0x4308, 0x201), (0x8000, ROOT+0x9003),
                       (0x9010, ROOT+0xa003), (0xa000, LDATA+1), (0xa008, LDATA+PAGE+2)):
        struct.pack_into("<Q", expected, off, value)
    assert img == expected
    return img


def live_tests(qemu, controller):
    image = live_image(controller)
    for case in ("peer-route", "usb-route", "peer-overrun", "peer-dma", "usb-fetch",
                 "block-clear", "block-tail", "late-event", "lost-ack", "live"):
        run(qemu, controller, image, case, LiveMachine)
    print("PASS selective USB retirement with live domain 2 DMA, vector 113 and shared INTx")
    print("PASS separate fault records for both IRTEs, peer bounds, 0200 and retired USB")
    print("PASS retained tables and peer service after two stalls, late event and lost acknowledgement")


def usb_tests(qemu, controller):
    image = subprocess.check_output([controller, "--usb-pages"])
    # Independently compare all 32 KiB, including unused contexts, leaves
    # and interrupt entries. Only the xHCI requester may have translations.
    expected = bytearray(subprocess.check_output([controller, "--pages"]) + bytes(4*PAGE))
    for off, value in ((0, ROOT+0x4001), (0x1000, 0x610001), (0x1008, 0x400a0),
                       (0x4a00, ROOT+0x5001), (0x4a08, 0x101), (0x5000, ROOT+0x6003),
                       (0x6010, ROOT+0x7003), (0x7000, DATA+1), (0x7008, DATA+PAGE+2)):
        struct.pack_into("<Q", expected, off, value)
    assert image == expected
    storage = subprocess.check_output([controller, "--storage-pages"])
    struct.pack_into("<Q", expected, 0x7010, DATA+2*PAGE+3)
    struct.pack_into("<8Q", expected, 0x2040, 0x11, 0, 0xd2, 0, 4, 0, 0x5149445200000065, ROOT+0x3040)
    assert storage == expected
    for case in ("irq-service", "no-eoi", "wrong-sector", "transient-stop", "early", "lost-ack",
                 "retired-usb", "retired-msi", "retired-dma", "block-clear", "block-tail", "read"):
        run(qemu, controller, storage, case, StorageMachine)
    print("PASS USB sector, 10 events, slot disable and halt, wrong data and transient BME detected")
    print("PASS fresh second wait, USB context and IRTE absent, 0200 denied, early and lost-ack refused")
    print("PASS guest serviced vectors 97 and 81, missing EOI left 97 in service and 81 pending")
    print("PASS supervisor stopped two blocked owners, checked retained state, fresh VM completed")
    for case in ("usb", "source", "reverse-read", "reverse-write"):
        run(qemu, controller, image, case, UsbMachine)
    for address in (CMD, EVT, DATA, DATA+PAGE):
        for read in (True, False):
            run(qemu, controller, image, (address, read), UsbMachine)
    print("PASS xHCI No Op, event and MSI, 0200 rejected on USB IRTE and 8 DMA attempts")
    print("LIMIT xHCI misdirected event left memory unchanged but signaled MSI without a fault")


def run(qemu, controller, image, case, machine=Machine):
    with tempfile.TemporaryDirectory(prefix="pro112-") as tmp:
        path = Path(tmp)
        bios = path/"halt.bin"
        if issubclass(machine, PeerDMA) or case in ("irq-service", "no-eoi"):
            rom = Path("build/tests/pro112-irq.bin").read_bytes()
            assert len(rom) == 65536
            bios.write_bytes(rom)
        else:
            bios.write_bytes(bytes(65520) + b"\xfa\xf4\xeb\xfd" + bytes(12))
        mask = hex(machine.dma_mask)
        args = [qemu, "-machine", "q35,accel=tcg", "-nodefaults", "-display", "none",
                "-bios", str(bios), "-m", "128", "-qtest-log", os.devnull,
                "-qtest", f"unix:{path}/test,server=on,wait=off",
                "-qmp", f"unix:{path}/mon,server=on,wait=off",
                "-device", f"intel-iommu,intremap=on,aw-bits={machine.aw}",
                "-device", "edu,addr=1c.0,multifunction=on",
                "-device", "pcie-root-port,id=rp,addr=1c.2,slot=3",
                "-device", f"edu,bus=rp,addr=0,dma_mask={mask}",
                "-object", "memory-backend-memfd,id=peer,size=1M,share=on",
                "-device", "ivshmem-plain,addr=0x10,memdev=peer"]
        if issubclass(machine, UsbMachine):
            args.extend(["-device", "qemu-xhci,addr=0x14,msi=on,msix=off"])
        if machine.shared_storage:
            args.extend(["-device", "edu,addr=1c.1"])
        elif issubclass(machine, PeerDMA):
            args.extend(["-device", f"edu,addr=0x6,dma_mask={mask}"])
        if issubclass(machine, StorageMachine):
            disk = path/"disk.raw"
            payload = bytes(512) if case == "wrong-sector" else SECTOR
            disk.write_bytes(bytes(512) + payload + SECOND + bytes(1024*1024-1536))
            args.extend(["-drive", f"if=none,id=disk,format=raw,readonly=on,file={disk}",
                         "-device", "usb-storage,drive=disk"])
        if machine.sata:
            args.extend(machine.sata_args(path, case))
        with (path/"log").open("w+") as log, subprocess.Popen(args, stdout=log, stderr=log) as vm:
            try:
                with socket.socket(socket.AF_UNIX) as test, socket.socket(socket.AF_UNIX) as mon:
                    for channel, name in ((test, "test"), (mon, "mon")):
                        channel.settimeout(3)
                        wait_for(lambda: connect(channel, path/name), "QEMU socket unavailable")
                    with test.makefile("rwb") as stream, mon.makefile("rwb") as monitor, subprocess.Popen(
                            [controller, "--q35"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as owner:
                        trial = machine(Witness(stream), monitor, owner, image)
                        try:
                            trial.qualify(case)
                        finally:
                            owner.stdin.close()
                            try:
                                status = owner.wait(timeout=3)
                            except subprocess.TimeoutExpired:
                                owner.kill()
                                owner.wait()
                                raise
                            if not trial.aborted:
                                assert status == 0
            except Exception:
                log.seek(0)
                print(case, log.read(), file=sys.stderr)
                raise
            finally:
                vm.terminate()
                try:
                    vm.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    vm.kill()
                    vm.wait()


def main(qemu, controller):
    if not __debug__:
        raise RuntimeError("assertions required")
    usb_tests(qemu, controller)
    live_tests(qemu, controller)
    image = subprocess.check_output([controller, "--pages"])
    run(qemu, controller, image, "held")
    print("PASS single-writer interval, 32 stimulus writes, shared INTx source live")
    for address in (RAM, PEER, ROOT, ROOT+PAGE, ROOT+2*PAGE, ROOT+3*PAGE):
        for read in (True, False):
            run(qemu, controller, image, (address, read))
    print("PASS 0200 DMA read/write faults for RAM, peer BAR and four owner pages")
    for case in ("tables", "fence", "transient", "remap", "compat", "compat-fenced"):
        run(qemu, controller, image, case)
    print("PASS INTx masked, remappable MSI fault, table and fence changes retained")
    print("LIMIT compatibility MSI delivered with bus mastering on, blocked with it off")


if __name__ == "__main__":
    main(*sys.argv[1:])
