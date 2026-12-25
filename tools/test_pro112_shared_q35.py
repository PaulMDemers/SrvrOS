"""Four-level Q35 handoff with xHCI and two sources on one level input."""
import struct
import sys
import time

from test_pro112_isolation_q35 import (BAR, CARD, CMD, EVT, LDATA, LIVE_MSI, OTHER, PAGE,
                                       ROOT, SECOND, SECTOR, USB, VTD, XBAR, Machine, StorageMachine,
                                       run, wait_for)
from test_pro112_four_q35 import DOORBELL, Low, four_image

EXTRA = 0xb0000000
SELECT, WINDOW = 0xfec00000, 0xfec00010
LEVEL, REMOTE = 0x8091, 1 << 14
INDEX = 0x50000  # Remappable format, index 2.


def storage_image(controller, source=0xff00):
    image = four_image(controller, 0)
    # Domain 2 belongs to xHCI instead of the second EDU. Keep its
    # private four-level walk and the same IOVAs as the retiring EDU.
    image[0x4a00:0x4a10] = image[0x4300:0x4310]
    image[0x4300:0x4310] = bytes(16)
    struct.pack_into("<Q", image, 0xa010, LDATA+2*PAGE+3)
    struct.pack_into("<Q", image, 0x1018, 0x40000 | USB)
    struct.pack_into("<QQ", image, 0x1020, 145 << 16 | 0x11, 0x40000 | source)
    return image


class Shared(Low, StorageMachine):
    shared_storage = True
    level_count = 2
    invalid_cases = ("missing-eoi", "wrong-sector", "bad-tag")

    def storage_plan(self):
        return [], []

    def release_storage(self):
        pass

    def setup(self):
        wait_for(lambda: self.c("readl", 0x500) == 1, "missing interrupt ROM")
        Machine.setup(self)
        assert self.cfg(0xe1, 0) == 0x11e81234
        self.cfg(0xe1, 0x10, "l", EXTRA)
        self.cfg(0xe1, 4, "w", 2)
        self.cmd, _ = self.prepare_usb(self.case, LDATA, LIVE_MSI)
        self.storage_commands(self.cmd, LDATA)
        # Another READ(10) at LBA 2. Use new data and status destinations,
        # a new tag and inactive cycle bits until after the handoff.
        struct.pack_into("<4sIIBBB16s", self.cmd, 0x980, b"USBC", 18, 512, 128, 0, 10,
                         bytes.fromhex("28000000000200000100"))
        struct.pack_into("<QII", self.cmd, 0x820, CMD+0x980, 31, 0x420)
        struct.pack_into("<QII", self.cmd, 0x730, EVT+0xb00, 512, 0x420)
        struct.pack_into("<QII", self.cmd, 0x740, EVT+0xd00, 13, 0x421)
        self.c("write", LDATA, PAGE, "0x"+self.cmd.hex())

    def enable_peer(self):
        # Program input 16 while masked, leave the selector on its low
        # word. No further IOAPIC selector writes during the handoff.
        self.c("writel", SELECT, 0x31)
        self.c("writel", WINDOW, INDEX)
        assert self.c("readl", WINDOW) == INDEX
        self.c("writel", SELECT, 0x30)
        self.c("writel", WINDOW, LEVEL)
        self.run_usb(CMD, EVT, True)

    def live_ready(self):
        return (self.cfg(USB, 4, "w") == 0x406 and self.cfg(USB, 0x72, "w") == 0x89
                and self.cfg(USB, 0x74) == LIVE_MSI and self.cfg(USB, 0x78) == 0
                and self.cfg(USB, 0x7c, "w") == 0 and self.c("readl", XBAR+0x40) == 5
                and not self.c("readl", XBAR+0x44) & 1
                and self.c("readl", SELECT) == 0x30
                and self.c("readl", WINDOW) == LEVEL | (REMOTE if self.in_service else 0)
                and (self.count < 9 or self.disk_bytes() == self.cmd+self.events))

    def disk_bytes(self):
        return self.c("read", LDATA, 2*PAGE).to_bytes(2*PAGE, "big")

    def publish(self, off, value):
        struct.pack_into("<I", self.cmd, off, value)
        self.c("writel", LDATA+off, value)

    def event(self, ep, *offsets):
        self.c("writel", XBAR+0x2000+4*bool(ep), ep)
        for off in offsets:
            flags = 1 << 24 | ep << 16 | (32 if ep else 33) << 10 | 1
            struct.pack_into("<QII", self.events, self.count*16, CMD+off, 1 << 24, flags)
            self.count += 1
        wait_for(lambda: self.c("readl", LDATA+PAGE+16*self.count-4) & 1, "missing disk event")

    def sources(self, first, second):
        return (self.c("readl", OTHER+0x24), self.c("readl", EXTRA+0x24)) == (first, second)

    def held(self, count):
        return (self.c("readl", WINDOW) == LEVEL | REMOTE and self.pending("ISR") == {145}
                and self.c("readl", 0x524) == self.c("readl", 0x534) == 1 << 17
                and self.c("readl", 0x528) == count and self.c("readl", 0x530) == count-1)

    def start_read(self):
        self.c("writel", OTHER+0x60, 1)
        wait_for(lambda: self.held(1), "missing shared level interrupt")
        self.c("writel", EXTRA+0x60, 1)
        assert self.sources(1, 1) and self.held(1)
        self.event(0, 0, 16, 32)
        self.event(1, 0x610)
        self.event(4, 0x800)
        struct.pack_into("<4sIIB", self.events, 0xa40, b"USBS", 16, 0, 1)
        self.event(3, 0x700)
        self.publish(0x81c, 0x421)
        self.event(4, 0x810)
        assert self.disk_bytes() == self.cmd+self.events
        assert self.held(1) and self.pending() == {113} and not self.c("readl", 0x520)
        self.in_service = True

    def interrupts_match(self, phase, pending, service):
        if self.in_service:
            return (phase == 3 and pending == {113} and service == {145} and self.held(1)
                    and self.sources(1, 1) and not self.c("readl", 0x520))
        return super().interrupts_match(phase, pending, service)

    def publish_tables(self):
        self.start_read()
        published = super().publish_tables()
        if self.case == "mask-pulse":
            # An unplanned change is still a breach when later readback
            # shows the original route. Both writes bypass the allowed plan.
            self.c("writel", WINDOW, LEVEL | 1 << 16)
            self.c("writel", WINDOW, LEVEL)
        return published

    def read_register(self, reg):
        if reg == 0x80 and self.posted:
            self.polls += 1
            assert self.in_service and self.disk_bytes() == self.cmd+self.events
            if self.polls == 4:
                self.c(*DOORBELL)
                self.posted = False
        return Machine.read_register(self, reg)

    def finish_read(self):
        # The command has completed its OUT transfer. Only now publish
        # the two IN TRBs for the sector and its command status wrapper.
        self.publish(0x71c, 0x421)
        self.events[0x800:0xa00] = SECTOR
        struct.pack_into("<4sIIB", self.events, 0xa00, b"USBS", 17, 0, 0)
        self.event(3, 0x710, 0x720)
        assert self.held(1) and self.pending() == {113}
        self.c("writel", OTHER+0x64, 1)
        assert self.sources(0, 1) and self.held(1)
        self.c("writel", 0x52c, 1)
        wait_for(lambda: self.held(2), "remaining source was not redelivered")
        assert self.pending() == {113} and not self.c("readl", 0x520)
        self.c("writel", EXTRA+0x64, 1)
        assert self.sources(0, 0) and self.held(2)
        self.release_storage()
        self.in_service = False
        if self.case == "missing-eoi":
            return
        self.c("writel", 0x52c, self.level_count)
        self.wait_for_usb()

    def wait_for_usb(self):
        wait_for(lambda: self.c("readl", 0x520) == 1, "disk interrupt was not serviced")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "missing EOI")
        assert self.c("readl", 0x530) == self.level_count and self.c("readl", WINDOW) == LEVEL
        assert self.c("readl", 0x51c) == 1 << 17
        if self.case == "bad-tag":
            self.c("writel", LDATA+PAGE+0xa04, 16)

    def second_read(self):
        assert self.count == 9 and self.c("readl", 0x520) == 1
        assert not self.q.plan
        self.q.plan = [("writeq", XBAR+0x1038, EVT+9*16+8),
                       ("writel", LDATA+0x82c, 0x421), ("writel", XBAR+0x2004, 4),
                       ("writel", LDATA+0x73c, 0x421), ("writel", XBAR+0x2004, 3)]
        self.c("writeq", XBAR+0x1038, EVT+9*16+8)
        self.publish(0x82c, 0x421)
        self.event(4, 0x820)
        self.publish(0x73c, 0x421)
        self.events[0xb00:0xd00] = SECOND
        struct.pack_into("<4sIIB", self.events, 0xd00, b"USBS", 18, 0, 0)
        self.event(3, 0x730, 0x740)
        wait_for(lambda: self.c("readl", 0x520) == 2, "second disk interrupt missing")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "second EOI missing")
        assert self.count == 12 and self.disk_bytes() == self.cmd+self.events
        assert self.c("readl", 0x51c) == 1 << 17 and self.c("readl", 0x530) == self.level_count
        assert self.buffers() == self.finished and not self.q.plan and not self.q.lost

    def completion(self):
        if not self.samples:
            self.finish_read()
        return super().completion()

    def after_handoff(self):
        last = self.level_count + 1
        # Recheck the line with only the surviving source, including
        # while the retired source is asserted behind its INTx mask.
        # Return all twelve event credits. Leave the disk configured
        # and running with MSI still enabled.
        self.q.plan = [("writeq", XBAR+0x1038, EVT+12*16+8)]
        self.c("writeq", XBAR+0x1038, EVT+12*16+8)
        assert self.c("readq", XBAR+0x1038) == EVT+12*16 and not self.q.plan
        self.q.plan = [("writel", addr, value) for addr, value in
                       ((BAR+0x60, 1), (EXTRA+0x60, 1), (EXTRA+0x64, 1), (0x52c, last), (BAR+0x64, 1))]
        self.c("writel", BAR+0x60, 1)
        assert self.c("readl", BAR+0x24) == 1 and self.c("readl", WINDOW) == LEVEL
        assert not self.pending("ISR") and self.c("readl", 0x528) == self.level_count
        self.c("writel", EXTRA+0x60, 1)
        wait_for(lambda: self.held(last), "shared line lost after retirement")
        self.c("writel", EXTRA+0x64, 1)
        self.c("writel", 0x52c, last)
        wait_for(lambda: self.c("readl", 0x530) == last, "shared EOI missing")
        assert self.c("readl", WINDOW) == LEVEL and not self.pending("ISR")
        assert self.c("readl", 0x528) == self.level_count+1 and self.c("readl", BAR+0x24) == 1
        self.c("writel", BAR+0x64, 1)
        assert self.c("readl", BAR+0x24) == 0 and not self.q.plan and self.guarded(False)

    def challenge(self, case, drained):
        # Deliberately leave the guard only at the end of a disposable VM.
        self.cfg(CARD, 4, "w", 0x406)
        if case == "old-dma":
            self.q.dma(BAR, EVT+0x800, write=True)
            self.fault(2, EVT)
        else:
            index = 1 if case == "disk-msi" else 2
            self.msi(LIVE_MSI+32*(index-1), 0, False)
            self.fault(0x26, index << 48)
        assert self.q.lost and self.image() == drained and not self.pending() and not self.pending("ISR")
        assert self.c("readl", 0x528) == self.level_count+1 and self.c("readl", 0x520) == 2
        assert self.disk_bytes() == self.cmd+self.events and self.buffers() == self.finished
        self.step(expected=False)

    def qualify(self, case):
        self.case = self.retirement_case = case
        self.stages, self.dirty = [], []
        self.epoch = 1 + time.monotonic_ns() % 0xfffffffe
        self.in_service = self.posted = False
        self.samples = self.polls = self.count = 0
        self.events = bytearray(PAGE)
        self.boot_predecessor()
        self.active = self.images[1]
        if case == "absent-route":
            # A latched remote IRR bit by itself does not prove delivery.
            # Keep the CPU gate closed so no vector can disappear via EOI.
            self.q.plan = [("writel", OTHER+0x60, 1)]
            self.c("writel", OTHER+0x60, 1)
            assert self.sources(1, 0) and self.c("readl", WINDOW) == LEVEL | REMOTE
            assert not self.q.lost and not self.q.plan and self.pending() == {81}
            self.fault(0x22, 2 << 48, source=0xffff)
            self.step(retire=True, epoch=self.epoch, expected=False)
            assert not self.stages and not self.writes and self.image() == self.active
            return
        self.revoked = bytearray(self.active)
        for off, length in ((0x1000, 16), (0x5000, 3*PAGE), (0xb000, 2*PAGE)):
            self.revoked[off:off+length] = bytes(length)
        drained = bytearray(self.revoked)
        struct.pack_into("<I", drained, 0x3040, 0x51494452)
        self.images.extend([None]*8 + [self.active, self.revoked, drained])
        self.submit()
        control, out_ep, in_ep = [("writel", XBAR+0x2004, i) for i in (1, 4, 3)]
        self.q.plan = [("writel", 0x518, 1), ("writel", BAR+0x64, 0x100),
                       ("outw", 0xcfe, 0x80), ("outw", 0xcfc, 0x402),
                       ("writel", OTHER+0x60, 1), ("writel", EXTRA+0x60, 1),
                       ("writel", XBAR+0x2000, 0), control, out_ep, in_ep,
                       ("writel", LDATA+0x81c, 0x421), out_ep]
        issue, release = self.storage_plan()
        self.q.plan += issue
        self.q.plan += [("writeq", ROOT+off, 0) for off in self.offsets]
        self.q.plan += [DOORBELL, ("writel", LDATA+0x71c, 0x421), in_ep,
                        ("writel", OTHER+0x64, 1), ("writel", 0x52c, 1),
                        ("writel", EXTRA+0x64, 1)]
        self.q.plan += release + [("writel", 0x52c, self.level_count)]
        if case == "missing-eoi":
            self.q.plan.pop()
        if case == "bad-tag":
            self.q.plan.append(("writel", LDATA+PAGE+0xa04, 16))
        delayed = case in ("lost-ack", "block-tail")
        invalid = case in self.invalid_cases
        success = not (delayed or invalid or case == "mask-pulse")
        self.step(retire=True, epoch=self.epoch, expected=success)
        assert self.stages == [0, 1, 2] and self.stopped and self.buffers() == self.finished
        if case == "mask-pulse":
            assert self.q.lost and self.held(1) and self.pending() == {113}
            assert self.c("readl", WINDOW) == LEVEL | REMOTE and not self.writes
            self.reject(self.revoked, 64)
            return
        assert not self.q.lost and self.writes == [(0x88, 128)]
        if delayed:
            assert self.aborted == (case == "block-tail") and self.posted
            assert not self.samples and not self.polls and self.held(1)
            self.reject(self.revoked, 64)
            # Deliver the one already posted write after the owner was
            # lost. Only the supervisor continues disk and IRQ service.
            self.c(*DOORBELL)
            self.posted = False
            self.finish_read()
            self.reject(drained, 128)
        else:
            assert self.polls == 4 and self.samples == (1 if invalid else 4)
        assert not self.q.plan and self.image() == drained and self.count == 9
        if invalid:
            self.check_invalid(case, drained)
            return
        self.second_read()
        self.after_handoff()
        if delayed:
            self.reject(drained, 128)
            return
        assert self.retired
        self.step()
        if case in ("disk-msi", "shared-msi", "old-dma"):
            self.challenge(case, drained)

    def check_invalid(self, case, drained):
        if case == "missing-eoi":
            assert self.held(2) and self.pending() == {113} and self.sources(0, 0)
            assert self.c("readl", 0x520) == 0
        else:
            expected = self.cmd+self.events
            if case == "wrong-sector":
                expected[PAGE+0x800:PAGE+0xa00] = bytes(512)
            else:
                struct.pack_into("<I", expected, PAGE+0xa04, 16)
            assert self.disk_bytes() == expected and self.c("readl", 0x520) == 1
        self.reject(drained, 128)


CASES = ("shared", "alternate-sid", "absent-route", "wrong-sector", "bad-tag", "missing-eoi", "mask-pulse",
         "lost-ack", "block-tail", "disk-msi", "shared-msi", "old-dma")


def main(qemu, controller, *cases):
    if not __debug__:
        raise RuntimeError("assertions required")
    for case in cases or CASES:
        assert case in CASES
        image = storage_image(controller, 0xabcd if case == "alternate-sid" else 0xff00)
        if case == "absent-route":
            image[0x1020:0x1030] = bytes(16)
        run(qemu, controller, image, case, Shared)
        if cases:
            print("PASS", case)
    if not cases:
        print("PASS concurrent four-level xHCI reads, two sectors, 12 events, shared level IRQ and redelivery")
        print("PASS data, status, EOI and route changes rejected, disk and IRQ service after two lost owners")
        print("PASS missing IOAPIC entry, retired DMA and both remappable MSI challenges faulted")
        print("LIMIT Q35 delivered the IOAPIC interrupt with either source ID field")


if __name__ == "__main__":
    main(*sys.argv[1:])
