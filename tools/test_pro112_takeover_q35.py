"""Cooperative predecessor in disposable Q35 only. No assigned PCI devices."""
import json
import struct
import sys
import time

from test_pro112_isolation_q35 import (BAR, CARD, CMD, COMPAT, DATA, EDU_BUF, EVT, LIVE, LIVE_MSI,
                                       PAGE, PORT, REMAP, ROOT, VTD, Machine, PeerDMA, live_image,
                                       run, wait_for)

# The predecessor alone creates this mapping. The incoming controller
# can clear entries and submit one prepared batch, never grant access.
CLEARS = (0x1000, 0xb000, 0x1008, 0xb008, 0x7000, 0x7008, 0x7010, 0x6010, 0x5000)


def predecessor(controller):
    image = bytearray(live_image(controller) + bytes(PAGE))
    # Keep 0030 on bus 00. Move domain 1 from xHCI to the EDU on bus 02.
    struct.pack_into("<Q", image, 0x20, ROOT+0xb001)
    image[0xb000:0xb010] = image[0x4a00:0x4a10]
    image[0x4a00:0x4a10] = bytes(16)
    struct.pack_into("<Q", image, 0x7010, 0)  # No USB output context.
    struct.pack_into("<Q", image, 0x1008, 0x40000 | CARD)
    struct.pack_into("<Q", image, 0x2040, CARD << 32 | 0x10031)
    # Independent byte image, including both idle queue slots, reserved
    # fields and the absence of all alternate bus roots/interrupt entries.
    expected = bytearray(12*PAGE)
    for off, value in ((0, ROOT+0x4001), (0x20, ROOT+0xb001),
                       (0x1000, 0x610001), (0x1008, 0x40200),
                       (0x1010, 0x710001), (0x1018, 0x40030),
                       (0x4300, ROOT+0x8001), (0x4308, 0x201),
                       (0x5000, ROOT+0x6003), (0x6010, ROOT+0x7003),
                       (0x7000, DATA+1), (0x7008, DATA+PAGE+2),
                       (0x8000, ROOT+0x9003), (0x9010, ROOT+0xa003),
                       (0xa000, 0x1900001), (0xa008, 0x1901002),
                       (0xb000, ROOT+0x5001), (0xb008, 0x101)):
        struct.pack_into("<Q", expected, off, value)
    struct.pack_into("<8Q", expected, 0x2000, 0x11, 0, 0xd2, 0, 4, 0, 0x5149444e00000065, ROOT+0x3000)
    struct.pack_into("<8Q", expected, 0x2040, 0x20000010031, 0, 0x100e2, 0, 0x14, 0,
                     0x5149445200000065, ROOT+0x3040)
    assert image == expected
    return image


class Takeover(PeerDMA, Machine):
    pages = 12
    initial_tail = 64
    enabled = stopped = False

    def buffers(self):
        return b"".join(self.c("read", DATA+off, PAGE).to_bytes(PAGE, "big")
                        for off in (0, PAGE, 2*PAGE))

    def guarded(self, install):
        command, msi = (0x406, 0x81) if self.enabled else (0x402, 0x80)
        return (not self.q.lost and self.cfg(CARD, 4, "w") == command
                and self.cfg(CARD, 0x42, "w") == msi and self.cfg(CARD, 0x44) == REMAP
                and self.cfg(CARD, 0x48) == self.cfg(CARD, 0x4c, "w") == 0
                and self.cfg(PORT, 4, "w") == 0x406 and self.cfg(PORT, 0x18) == 0x020200
                and self.live_ready())

    def live_ready(self):
        return (self.cfg(LIVE, 4, "w") == 0x406 and self.cfg(LIVE, 0x42, "w") == 0x81
                and self.cfg(LIVE, 0x44) == LIVE_MSI and self.cfg(LIVE, 0x48) == 0
                and self.cfg(LIVE, 0x4c, "w") == 0)

    def enable_peer(self):
        self.cfg(LIVE, 0x42, "w", 0x81)
        self.cfg(LIVE, 4, "w", 0x406)

    def boot_predecessor(self):
        self.setup()
        self.cfg(CARD, 0x44, "l", REMAP)
        self.cfg(CARD, 0x4c, "w", 0)
        assert self.c("readl", VTD+0x1c) == 0
        for reg, value in ((0x20, ROOT), (0x18, 0x40000000), (0xb8, ROOT+PAGE+7),
                           (0x18, 0x01000000), (0x90, ROOT+2*PAGE), (0x18, 0x04000000),
                           (0x88, self.initial_tail), (0x18, 0x06000000), (0x18, 0x86000000)):
            self.c("writel", VTD+reg, value)
            if self.case == "pointers" and reg == 0x18 and value == 0x01000000:
                break
        self.enable_peer()
        self.q.handoff = self.q.sealed = True
        self.step(cold_probe=True)
        assert not self.q.lost and self.guarded(False)
        if self.case == "pointers":
            assert self.c("readl", VTD+0x1c) == 0x41000000, hex(self.c("readl", VTD+0x1c))
            return
        assert self.image() == self.images[int(self.initial_tail == 64)]
        assert self.c("readl", VTD+0x1c) == 0xc7000000
        assert self.c("readl", VTD+0x34) == 0 and self.pending() == {81}

    @staticmethod
    def dma(src, dst, command):
        return [("writeq", BAR+off, value) for off, value in
                ((0x80, src), (0x88, dst), (0x90, 8), (0x98, command))]

    def clock(self, running):
        # Freeze virtual time only while arranging the inherited busy
        # sample. Host scheduling and slow guard reads must not decide
        # whether the final EDU transfer has already completed.
        cmd, event = ("cont", "RESUME") if running else ("stop", "STOP")
        self.monitor.write((json.dumps({"execute": cmd})+"\n").encode())
        self.monitor.flush()
        replies = [json.loads(self.monitor.readline()) for _ in range(2)]
        replies.remove({"return": {}})
        assert replies[0]["event"] == event
        assert self.qmp("query-status")["running"] is running

    def submit(self):
        # Prove that both mappings work before leaving another write in flight.
        words = struct.pack("<QQ", 0x1200000000+self.epoch, 0x3400000000+self.epoch)
        self.finished = words.ljust(PAGE, b"\0") + words.ljust(PAGE, b"\0") + bytes(PAGE)
        self.busy = self.finished[:PAGE+8] + bytes(2*PAGE-8)
        src, dst = self.iova+CMD, self.iova+EVT
        transfers = [self.dma(src, EDU_BUF, 1), self.dma(EDU_BUF, dst, 3),
                     self.dma(src+8, EDU_BUF, 1), self.dma(EDU_BUF, dst+8, 7)]
        self.q.plan = ([("write", DATA, 16, "0x"+words.hex()), ("outw", 0xcfe, 0x81),
                        ("outw", 0xcfc, 0x406)] + [op for td in transfers for op in td])
        self.c("write", DATA, 16, "0x"+words.hex())
        self.cfg(CARD, 0x42, "w", 0x81)
        self.cfg(CARD, 4, "w", 0x406)
        self.enabled = True
        for i, td in enumerate(transfers):
            if i == 3:
                assert self.buffers() == self.busy and not self.q.lost
                self.clock(False)
            for op in td:
                self.c(*op)
            if i < 3:
                wait_for(lambda: not self.c("readq", BAR+0x98) & 1, "old work stalled")
        assert not self.q.plan and self.c("readq", BAR+0x98) & 1

    def release(self):
        self.c("writel", 0x518, 2 if self.case == "no-eoi" else 1)
        if self.case == "no-eoi":
            wait_for(lambda: self.c("readl", 0x50c) == 1, "old vector missing")
            assert self.pending("ISR") == {97} and self.pending() == {81}
            return
        wait_for(lambda: self.c("readl", 0x514) == 1, "old control vector missing")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "old EOI missing")
        self.c("writel", BAR+0x64, 0x100)
        self.cfg(CARD, 0x42, "w", 0x80)
        self.cfg(CARD, 4, "w", 0x402)
        self.enabled = False
        self.stopped = self.case != "no-release"

    def interrupts_match(self, phase, pending, service):
        return not service and (phase < 2 or not pending)

    def observation(self, phase):
        if phase < 3:
            assert phase == len(self.stages)
            self.stages.append(phase)
        if phase == 1:
            if self.case == "early-fence":
                self.cfg(CARD, 4, "w", 0x402)
            self.clock(True)
            wait_for(lambda: not self.c("readq", BAR+0x98) & 1, "last DMA stalled")
        if phase == 2:
            self.release()
        if phase == 3 and self.case == "reappears":
            # Restore the final PCI value. The write witness must still fail.
            self.cfg(CARD, 4, "w", 0x406)
            self.cfg(CARD, 4, "w", 0x402)
        command = self.cfg(CARD, 4, "w")
        control = self.cfg(CARD, 0x42, "w")
        running = self.c("readq", BAR+0x98) & 1
        status = self.c("readl", BAR+0x24)
        pending, service = self.pending(), self.pending("ISR")
        data = self.buffers()
        served = self.c("read", 0x500, 28).to_bytes(28, "big") == struct.pack(
            "<7I", 1, 1, 2, 1, 1 << 17, 1, 1)
        if phase == 0:
            assert running and not status and data == self.busy and pending == {81} and not service
        if status not in (0, 0x100) or not self.interrupts_match(phase, pending, service):
            return 0
        flags = ((command & 4) >> 2 | (control & 1) << 1 | running << 2 |
                 int(data == self.finished) << 3 | int(bool(status)) << 4 |
                 int(97 in pending) << 5 | int(served) << 6 | int(self.stopped) << 7)
        epoch = self.epoch-1 if self.case == "stale" and phase == 2 else self.epoch
        return epoch << 32 | flags

    def publish_retirement(self):
        super().publish_retirement()
        if self.case == "late-write":
            # Fault injection outside the controller. A matching queue
            # status cannot excuse damage to the old completion buffer.
            self.c("writeq", DATA+PAGE, 0)

    def reject(self, snapshot, tail):
        assert not self.retired and self.image() == snapshot
        assert self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == tail
        assert self.c("readl", VTD+0x34) == 0
        if not self.aborted:
            self.step(retire=True, epoch=self.epoch, expected=False)
            self.step(expected=False)
        assert self.image() == snapshot

    def compatibility(self, enabled):
        # Observe the guest handler, since a serviced interrupt can leave
        # the APIC empty. The sender is deliberately outside the guard.
        if enabled:
            self.cfg(CARD, 4, "w", 0x406)
        self.cfg(CARD, 0x44, "l", COMPAT)
        self.cfg(CARD, 0x4c, "w", 97)
        self.cfg(CARD, 0x42, "w", 0x81)
        self.c("writel", BAR+0x60, 1)
        assert self.c("readl", BAR+0x24) == 1
        if enabled:
            wait_for(lambda: self.c("readl", 0x50c) == 2, "compatibility control missing")
        self.c("writel", BAR+0x64, 1)
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "compatibility EOI missing")
        assert self.c("readl", 0x50c) == 1+int(enabled) and self.c("readl", VTD+0x34) == 0
        assert self.c("readl", 0x520) == 1 and self.buffers() == self.finished

    def challenge(self, case, drained, copies=1):
        # Each deliberate breach of the PCI guard uses a separate VM.
        if case in ("compat-on", "compat-off"):
            self.compatibility(case == "compat-on")
            assert self.image() == drained and self.q.lost
            self.step(expected=False)
            return
        self.cfg(CARD, 4, "w", 0x406)
        if case == "old-msi":
            self.msi(REMAP, 0, False)
            self.fault(0x22, 0)
        else:
            self.q.dma(BAR, self.iova+EVT+8, write=True)
            self.fault(2, self.iova+EVT)
        assert not self.pending() and not self.pending("ISR") and self.image() == drained
        self.check_buffers(copies, challenged=True)
        self.step(expected=False)

    def qualify(self, case):
        self.case, self.stages = case, []
        self.epoch = 1 + time.monotonic_ns() % 0xfffffffe
        self.retirement_case = case
        self.boot_predecessor()
        active = self.images[1]
        revoked = bytearray(active)
        for offset, length in ((0x1000, 16), (0x5000, 3*PAGE), (0xb000, PAGE)):
            revoked[offset:offset+length] = bytes(length)
        drained = bytearray(revoked)
        struct.pack_into("<I", drained, 0x3040, 0x51494452)
        self.images.extend([None, None, active, revoked, drained])
        if case == "pointers":
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and self.image() == self.images[0]
            return
        if case == "advanced-queue":
            # The old producer has already consumed the first descriptor
            # of the expected next batch. Never back up the queue tail.
            self.q.plan = [("writel", VTD+0x88, 80)]
            self.c("writel", VTD+0x88, 80)
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and not self.q.lost
            self.reject(active, 80)
            return
        if case in ("stale-wait", "extra-entry"):
            # Inject an unexpected inherited word before authority transfer.
            offset, value = (0x3040, 0x51494452) if case == "stale-wait" else (0x1020, 1)
            self.q.plan = [("writeq", ROOT+offset, value)]
            self.c("writeq", ROOT+offset, value)
            changed = self.image()
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and not self.q.lost
            self.reject(changed, 64)
            return

        self.submit()
        release = [("writel", 0x518, 2 if case == "no-eoi" else 1), ("writel", BAR+0x64, 0x100),
                   ("outw", 0xcfe, 0x80), ("outw", 0xcfc, 0x402)]
        clears = [("writeq", ROOT+off, 0) for off in CLEARS]
        self.q.plan = release + clears + [("writel", VTD+0x88, 128)]
        if case == "early-fence":
            self.q.plan = [release[-1]]
        if case == "late-write":
            self.q.plan.append(("writeq", DATA+PAGE, 0))
        success = case in ("takeover", "old-msi", "old-dma", "compat-on", "compat-off")
        self.step(retire=True, epoch=self.epoch, expected=success)
        assert self.q.lost == (case == "reappears")
        assert self.aborted == case.startswith("block-")
        if case == "block-pending":
            self.clock(True)
            wait_for(lambda: not self.c("readq", BAR+0x98) & 1, "old engine stalled")
            assert self.buffers() == self.finished and self.pending() == {81, 97}
            assert self.stages == [0] and not self.writes
            self.reject(active, 64)
            return
        if case in ("early-fence", "no-eoi", "stale", "no-release", "reappears"):
            assert not self.writes
            if case == "early-fence":
                assert self.buffers() == self.busy and self.c("readl", BAR+0x24) == 0x100
            self.reject(active, 64)
            return

        assert self.stages == [0, 1, 2] and self.guarded(False)
        snapshot, tail = drained, 128
        if case == "block-clear":
            snapshot = bytearray(active)
            for off in CLEARS[:2]:
                struct.pack_into("<Q", snapshot, off, 0)
            tail = 64
        assert self.writes == ([(0x88, 128)] if tail == 128 else [])
        if success:
            assert self.retired and self.image() == drained
        else:
            self.reject(snapshot, tail)
        self.protected_buffers = self.finished
        if case == "late-write":
            corrupted = bytearray(self.finished)
            struct.pack_into("<Q", corrupted, PAGE, 0)
            self.protected_buffers = corrupted
        # Only the independent peer continues. The old requester stays
        # fenced, including after an ambiguous tail or a blocked owner.
        self.q.plan = self.transfer(0)
        self.start_copy(0)
        self.finish_copy(0)
        assert not self.q.plan and self.guarded(False) and self.image() == snapshot
        if success:
            self.step()
            if case != "takeover":
                self.challenge(case, drained)


CASES = ("pointers", "advanced-queue", "stale-wait", "extra-entry", "early-fence", "no-eoi", "stale",
         "no-release", "reappears", "block-pending", "block-clear", "block-tail",
         "lost-ack", "late-write", "old-dma", "old-msi", "compat-on", "compat-off", "takeover")


def main(qemu, controller, *cases):
    if not __debug__:
        raise RuntimeError("assertions required")
    image = predecessor(controller)
    for case in cases or CASES:
        assert case in CASES
        run(qemu, controller, image, case, Takeover)
        if cases:
            print("PASS", case)
    if not cases:
        print("PASS Q35 handoff: inherited DMA and IRQ drained, peer live, old DMA and MSI faulted")
        print("LIMIT guest handled compatibility MSI after BME restored, no delivery with BME off")
        print("PASS preflight refusals, incomplete transfers, three blocked owners and lost acknowledgement")


if __name__ == "__main__":
    main(*sys.argv[1:])
