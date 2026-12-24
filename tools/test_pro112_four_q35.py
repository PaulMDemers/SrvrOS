"""Four-level Q35 handoff. Delays belong to the supervisor, not to QEMU."""
import struct
import sys
import time

from test_pro112_isolation_q35 import BAR, CARD, CMD, PAGE, ROOT, VTD, run
from test_pro112_takeover_q35 import CLEARS, Takeover, predecessor

DOORBELL = ("writel", VTD+0x88, 128)


def four_image(controller, slot):
    # Keep the independently checked three lower levels. Index one in
    # each private PML4 forces an actual walk above the 39-bit boundary.
    image = predecessor(controller) + bytes(2*PAGE)
    for ctx, top, lower, domain in ((0xb000, 0xc000, 0x5000, 1), (0x4300, 0xd000, 0x8000, 2)):
        struct.pack_into("<QQ", image, ctx, ROOT+top+1, domain << 8 | 2)
        struct.pack_into("<Q", image, top+8*slot, ROOT+lower+3)
    return image


class Four(Takeover):
    aw, pages, iova = 48, 14, 1 << 39
    dma_mask = 0xffffffffffff
    handoff_action = 5
    offsets = CLEARS + (0xc008,)

    def stage_clear(self, reg):
        # Split CPU and device views. No write reaches guest RAM here.
        assert reg == ROOT+self.offsets[len(self.dirty)]
        self.dirty.append(("writeq", reg, 0))

    def publish_tables(self):
        assert self.image() == self.active and len(self.dirty) == len(self.offsets)
        assert not self.writes and self.guarded(False)
        for op in self.dirty:
            if self.case == "hidden-line" and op[1] == ROOT+self.offsets[-1]:
                continue
            self.c(*op)
        # Fault injection can report success despite a missing write.
        # The controller must still require a full device-view comparison.
        return self.case != "publish-failed"

    def publish_retirement(self):
        assert self.image() == self.revoked and self.guarded(False)
        assert self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == 64
        # Model one posted doorbell. QEMU itself processes it immediately
        # upon receipt. Do not synthesize register values or a wait write.
        self.posted = True

    def read_register(self, reg):
        if reg == 0x80 and self.posted:
            self.polls += 1
            if self.polls == 1:
                self.start_copy(0)
                self.finish_copy(0)
                assert self.image() == self.revoked
            if self.polls == 4:
                self.c(*DOORBELL)
                self.posted = False
                if self.case == "late-damage":
                    self.c("writeq", ROOT+0xd008, 0)
            else:
                assert self.c("readq", VTD+0x80) == 64
        return super().read_register(reg)

    def completion(self):
        # Model an old CPU cache line even though the device write landed.
        # A nonzero unexpected generation must end the attempt immediately.
        assert not self.posted and self.c("readq", VTD+0x80) == 128
        word = self.c("readl", ROOT+0x3040)
        assert word == 0x51494452
        self.samples += 1
        if self.case == "wrong-token":
            return 0x5149444e
        return 0 if self.samples < 4 else word

    def qualify(self, case):
        self.case = self.retirement_case = case
        self.stages, self.dirty = [], []
        self.epoch = 1 + time.monotonic_ns() % 0xfffffffe
        self.posted = False
        self.samples = self.polls = 0
        if case == "prior-queue":
            self.initial_tail = 48
        self.boot_predecessor()
        self.active = self.images[1]
        self.revoked = bytearray(self.active)
        for off, length in ((0x1000, 16), (0x5000, 3*PAGE), (0xb000, 2*PAGE)):
            self.revoked[off:off+length] = bytes(length)
        drained = bytearray(self.revoked)
        struct.pack_into("<I", drained, 0x3040, 0x51494452)
        self.images.extend([None]*(5 if self.iova else 8) + [self.active, self.revoked, drained])
        if case == "prior-queue":
            # The predecessor has not submitted its wait yet. Finishing
            # it later must not revive the refused handoff object.
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and not self.dirty
            self.reject(self.images[0], 48)
            self.q.plan = [("writel", VTD+0x88, 64)]
            self.c("writel", VTD+0x88, 64)
            self.reject(self.active, 64)
            return
        if case in ("low-alias", "wrong-level"):
            off, value = (0xc000, ROOT+0x5003) if case == "low-alias" else (0xb008, 0x101)
            self.q.plan = [("writeq", ROOT+off, value)]
            self.c("writeq", ROOT+off, value)
            changed = self.image()
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and not self.dirty
            self.reject(changed, 64)
            return
        if case == "low-read":
            # Deliberate test stimulus outside the handoff. Same lower
            # 39 bits, absent PML4[0]. Require the actual fault record.
            self.cfg(CARD, 4, "w", 0x406)
            self.q.dma(BAR, CMD)
            self.fault(6, CMD, read=True, pasid=0xffff)
            assert self.q.lost and self.image() == self.active
            return
        self.submit()
        self.protected_buffers = self.finished
        plan = [("writel", 0x518, 1), ("writel", BAR+0x64, 0x100),
                ("outw", 0xcfe, 0x80), ("outw", 0xcfc, 0x402)]
        plan += [("writeq", ROOT+off, 0) for off in self.offsets]
        if case == "hidden-line":
            plan.pop()
        before_tail = case in ("hidden-line", "publish-failed")
        if not before_tail:
            plan += self.transfer(0) + [DOORBELL]
        if case == "late-damage":
            plan.append(("writeq", ROOT+0xd008, 0))
        self.q.plan = plan
        success = case in ("four", "old-dma", "old-msi")
        self.step(retire=True, epoch=self.epoch, expected=success)
        assert self.stages == [0, 1, 2] and self.guarded(False)
        assert self.writes == ([] if before_tail else [(0x88, 128)])
        if before_tail:
            expected = bytearray(self.revoked)
            if case == "hidden-line":
                off = self.offsets[-1]
                expected[off:off+8] = self.active[off:off+8]
            self.reject(expected, 64)
        elif case in ("block-tail", "lost-ack"):
            assert self.aborted == (case == "block-tail") and self.posted and not self.polls and not self.samples
            self.reject(self.revoked, 64)
            self.start_copy(0)
            self.finish_copy(0)
            self.c(*DOORBELL)
            self.reject(drained, 128)
        else:
            assert self.polls == 4 and self.samples == (1 if case == "wrong-token" else 4)
            if case == "late-damage":
                struct.pack_into("<Q", drained, 0xd008, 0)
            if success:
                assert self.retired and self.image() == drained
                assert not self.q.plan
                self.q.plan = self.transfer(1)
                self.start_copy(1)
                self.finish_copy(1)
                self.step()
                if case != "four":
                    self.challenge(case, drained, copies=2)
            else:
                self.reject(drained, 128)
        assert not self.q.plan


class Low(Four):
    # Match the observed Linux masks. PML4[0] remains mandatory even
    # when every address fits in 32 bits.
    iova, dma_mask, handoff_action = 0, 0xffffffff, 6
    offsets = CLEARS + (0xc000,)


LOW_CASES = ("four", "old-dma", "old-msi", "hidden-line", "lost-ack")
CASES = ("four", "low-read", "low-alias", "wrong-level", "prior-queue", "hidden-line",
         "publish-failed", "block-tail", "wrong-token", "late-damage", "old-dma", "old-msi")


def main(qemu, controller, *cases):
    if not __debug__:
        raise RuntimeError("assertions required")
    image = four_image(controller, 1)
    for case in cases or CASES:
        assert case in CASES
        run(qemu, controller, image, case, Four)
        if cases:
            print("PASS", case)
    if not cases:
        low = four_image(controller, 0)
        for case in LOW_CASES:
            run(qemu, controller, low, case, Low)
        print("PASS 32-bit masks, four-level peer and requester, hidden PML4[0] and lost acknowledgement")
        print("PASS four levels, bit 39 in both domains, low alias and old DMA/MSI faulted")
        print("PASS peer service before delayed tail, delayed CPU view, hidden clear and late damage")
        print("PASS prior queue refused, blocked owner retained through late delivery without retry")


if __name__ == "__main__":
    main(*sys.argv[1:])
