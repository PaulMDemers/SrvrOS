"""Park a SATA write or flush across the four-level USB handoff. Disposable disks only."""
import struct
import sys

from test_pro112_isolation_q35 import CMD, EVT, PAGE, run, wait_for
from test_pro112_sata_q35 import ABAR, MEM, PORT, Dual, dual_image
from test_pro112_shared_q35 import Shared

PAYLOAD = bytes((i*83+5) & 255 for i in range(512))
WRITE, FLUSH, READ = 0x35, 0xea, 0x25
BREAKS = {WRITE: "write_aio", FLUSH: "flush_to_disk", READ: "read_aio"}


class Flush(Dual):
    invalid_cases = Dual.invalid_cases + ("write-error", "flush-error")

    def ready_status(self):
        return 0x50 if self.finished_commands else 0x130

    def setup(self):
        super().setup()
        # Slot zero spans publication. For the flush cases, write LBA 1
        # in slot two first. Slot one reads it into a separate page.
        self.commands = (WRITE, READ, FLUSH) if self.case in ("write", "write-error") else (FLUSH, READ, WRITE)
        buf = bytearray(4*PAGE)
        buf[3*PAGE:3*PAGE+512] = PAYLOAD
        for slot, cmd in enumerate(self.commands):
            off = 2*PAGE + 256*slot
            data = cmd != FLUSH
            struct.pack_into("<HHIQ", buf, 32*slot, 0x45 if cmd == WRITE else 5, int(data), 0, CMD+off)
            struct.pack_into("<8B", buf, off, 0x27, 0x80, cmd, 0, int(data), 0, 0, 0x40)
            if data:
                buf[off+12] = 1
                address = EVT+2*PAGE if cmd == WRITE else EVT
                struct.pack_into("<QII", buf, off+128, address, 0, 0x800001ff)
        self.c("write", MEM, len(buf), "0x"+buf.hex())
        self.sata_buf = buf
        self.finished_commands = []

    def sata_bytes(self):
        return self.c("read", MEM, 4*PAGE).to_bytes(4*PAGE, "big")

    def issue(self, slot):
        assert self.slot is None and self.sata_ready()
        cmd = self.commands[slot]
        assert cmd == (WRITE, FLUSH, READ)[len(self.finished_commands)]
        self.monitor_disk(f"break {BREAKS[cmd]} parked")
        self.c("writel", PORT+0x38, 1 << slot)
        self.monitor_disk("wait_break parked")
        self.slot = slot
        assert self.sata_ready()

    def resume(self):
        assert self.sata_ready()
        cmd = self.commands[self.slot]
        if self.slot == 0 and self.case in ("write-error", "flush-error"):
            return self.resume_error("write", int(cmd == WRITE))
        self.monitor_disk("resume parked")
        wait_for(lambda: not self.c("readl", PORT+0x38), "slot still issued")
        assert self.c("readl", PORT+0x10) == self.c("readl", ABAR+8) == 1
        assert self.c("readl", PORT+0x20) == 0x50
        if cmd != FLUSH:
            struct.pack_into("<I", self.sata_buf, 32*self.slot+4, 512)
        lba = 0 if cmd == FLUSH else 2
        struct.pack_into("<4I", self.sata_buf, 0x440, 0x504034, 0x40000000+lba, 0, 0)
        if cmd == READ:
            self.sata_buf[PAGE:PAGE+512] = PAYLOAD
        if self.slot == 0:
            self.completed = 1
        elif self.slot == 1:
            self.completed = 2
        self.finished_commands.append(cmd)
        self.slot = None
        assert self.sata_bytes() == self.sata_buf

    def storage_plan(self):
        issue, release = super().storage_plan()
        if self.commands[0] == FLUSH:
            issue = [("writel", PORT+0x38, 4)] + self.ack_plan(preliminary=True) + issue
        return issue, release

    def start_read(self):
        Shared.start_read(self)
        if self.commands[0] == FLUSH:
            self.issue(2)
            self.resume()
            self.ack(preliminary=True)
            assert self.held(1) and self.pending() == {113}
        self.issue(0)

    def second_read(self):
        if self.commands[0] == WRITE:
            assert not self.q.plan
            self.q.plan = [("writel", PORT+0x38, 4)]
            self.issue(2)
            self.complete_standalone()
        super().second_read()
        assert self.finished_commands == [WRITE, FLUSH, READ]

    def check_invalid(self, case, drained):
        super().check_invalid(case, drained)
        if case in ("write-error", "flush-error"):
            assert self.finished_commands == ([] if case == "write-error" else [WRITE])
            return
        assert self.finished_commands == [WRITE, FLUSH]
        self.second_read()
        self.reject(drained, 128)


CASES = ("flush", "write", "write-error", "flush-error", "stuck-irq", "late-sata", "lost-ack", "block-tail", "old-dma")


def main(qemu, controller, *cases):
    if not __debug__:
        raise RuntimeError("assertions required")
    for case in cases or CASES:
        assert case in CASES
        table = dual_image(controller)
        struct.pack_into("<Q", table, 0x12018, MEM+3*PAGE+1)
        run(qemu, controller, table, case, Flush)
        print("PASS SATA write and flush handoff with USB", case)


if __name__ == "__main__":
    main(*sys.argv[1:])
