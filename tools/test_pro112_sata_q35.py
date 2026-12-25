"""Two disposable block devices under a four-level Q35 handoff. No host disks."""
import json
import struct
import subprocess
import sys

from test_pro112_isolation_q35 import CMD, EVT, PAGE, ROOT, run, wait_for
from test_pro112_shared_q35 import Shared, storage_image

RP05, SATA = 0xe4, 0x400
ABAR, MEM = 0xa0000000, 0x1a00000
PORT = ABAR+0x100
A = bytes((i*11+73) & 255 for i in range(512))
B = bytes((i*53+31) & 255 for i in range(512))


def dual_image(controller):
    # A third private domain for the controller behind the second bridge.
    table = storage_image(controller) + bytes(5*PAGE)
    for off, value in ((0x40, ROOT+0xe001), (0xe000, ROOT+0xf001), (0xe008, 0x302),
                       (0xf000, ROOT+0x10003), (0x10000, ROOT+0x11003), (0x11010, ROOT+0x12003),
                       (0x12000, MEM+3), (0x12008, MEM+PAGE+2), (0x12010, MEM+2*PAGE+1)):
        struct.pack_into("<Q", table, off, value)
    return table


ERROR_EVENTS = {"sata-error": "read_aio", "write-error": "write_aio", "flush-error": "flush_to_disk"}


class Dual(Shared):
    pages = 19
    sata = True

    @staticmethod
    def sata_args(path, case):
        raw, disk = path/"sata.raw", path/"sata.qcow2"
        raw.write_bytes(bytes(512)+(B if case == "wrong-sata" else A)+B+bytes(1024*1024-1536))
        subprocess.run(["qemu-img", "convert", "-f", "raw", "-O", "qcow2", raw, disk], check=True)
        config = ""
        if case in ERROR_EVENTS:
            # Keep the rule armed through any backend reads before command issue.
            config = path/"fail.cfg"
            config.write_text(f'[inject-error]\nevent = "{ERROR_EVENTS[case]}"\nerrno = "5"\nonce = "off"\n')
        return ["-device", "pcie-root-port,id=rp5,addr=1c.4,slot=5,chassis=5",
                "-device", "ich9-ahci,id=ahci,bus=rp5,addr=0",
                "-drive", f"if=none,id=sata,format=qcow2,file=blkdebug:{config}:{disk}",
                "-device", "ide-hd,drive=sata,bus=ahci.0"]

    def setup(self):
        super().setup()
        assert self.cfg(RP05, 0) == 0xc1b36
        self.cfg(RP05, 0x18, "l", 0x040400)
        self.cfg(RP05, 0x20, "l", 0xa000a000)
        self.cfg(RP05, 4, "w", 6)
        assert self.cfg(SATA, 0) == 0x29228086
        self.cfg(SATA, 0x24, "l", ABAR)
        self.cfg(SATA, 4, "w", 2)
        buf = bytearray(3*PAGE)
        for slot in range(2):
            off = 2*PAGE + slot*256
            struct.pack_into("<HHIQ", buf, slot*32, 5, 1, 0, CMD+off)
            struct.pack_into("<BBBBBBBB", buf, off, 0x27, 0x80, 0x25, 0, slot+1, 0, 0, 0x40)
            buf[off+12] = 1
            struct.pack_into("<QII", buf, off+128, EVT+slot*512, 0, 0x800001ff)
        self.c("write", MEM, len(buf), "0x"+buf.hex())
        self.sata_buf = buf

    def monitor_disk(self, command):
        output = self.qmp("human-monitor-command", **{"command-line": f'qemu-io sata "{command}"'})
        assert not output, (command, output)

    def enable_peer(self):
        super().enable_peer()
        self.cfg(SATA, 4, "w", 6)
        self.c("writel", PORT, CMD)
        self.c("writel", PORT+8, CMD+0x400)
        self.c("writel", PORT+0x18, 0x16)
        self.c("writel", PORT+0x10, 0xffffffff)
        self.c("writel", ABAR+8, 1)
        self.c("writel", PORT+0x14, 0x40000001)
        self.c("writel", ABAR+4, 0x80000002)
        self.c("writel", PORT+0x18, 0x17)

        self.slot = None
        self.completed = 0
        # Initial device signature in the received D2H register FIS.
        struct.pack_into("<III", self.sata_buf, 0x440, 0x1304034, 0xa0000001, 0)
        self.sata_buf[0x44c] = 1

    invalid_cases = Shared.invalid_cases + ("wrong-sata", "short-count", "late-sata", "stuck-irq", "sata-error")

    def sata_bytes(self):
        return self.c("read", MEM, 3*PAGE).to_bytes(3*PAGE, "big")

    def ready_status(self):
        return 0x50 if self.completed else 0x130

    def sata_ready(self):
        active = 0 if self.slot is None else 1 << self.slot
        port = ((0, CMD), (4, 0), (8, CMD+0x400), (12, 0), (0x10, 0), (0x14, 0x40000001),
                (0x18, 0xc017), (0x20, self.ready_status()), (0x24, 0x101),
                (0x28, 0x113), (0x30, 0), (0x34, 0), (0x38, active))
        return (self.cfg(RP05, 4, "w") == 6 and self.cfg(RP05, 0x18) == 0x040400
                and self.cfg(RP05, 0x20) == 0xa000a000 and self.cfg(SATA, 4, "w") == 6
                and self.cfg(SATA, 0x24) == ABAR and self.cfg(SATA, 0x80) == 0x80a805
                and self.c("readl", ABAR+4) == 0x80000002 and self.c("readl", ABAR+8) == 0
                and all(self.c("readl", PORT+off) == val for off, val in port)
                and self.sata_bytes() == self.sata_buf)

    def live_ready(self):
        return (super().live_ready() and self.sata_ready()
                and (not self.samples or self.completed >= 1))

    def issue(self, slot):
        assert self.slot is None and self.completed == slot and self.sata_ready()
        self.monitor_disk("break read_aio parked")
        self.c("writel", PORT+0x38, 1 << slot)
        self.monitor_disk("wait_break parked")
        self.slot = slot
        assert self.sata_ready()

    def start_read(self):
        super().start_read()
        self.issue(0)

    def read_register(self, reg):
        if reg == 0x80 and self.posted:
            assert self.slot == 0 and self.sata_ready()
        return super().read_register(reg)

    def resume_error(self, operation="read", lba=1):
        # A reported block error emits an asynchronous event in addition
        # to the QMP reply. Require both, in either order, on this socket.
        args = {"command-line": 'qemu-io sata "resume parked"'}
        packet = dict(execute="human-monitor-command", arguments=args)
        self.monitor.write((json.dumps(packet)+"\n").encode())
        self.monitor.flush()
        replies = [json.loads(self.monitor.readline()) for _ in range(2)]
        replies.remove({"return": ""})
        event, = replies
        assert event["event"] == "BLOCK_IO_ERROR"
        data = event["data"]
        assert (data["device"], data["operation"], data["action"]) == ("sata", operation, "report"), event
        wait_for(lambda: self.c("readl", PORT+0x10) == 1 << 30, "missing task file error")
        assert self.c("readl", ABAR+8) == 1
        struct.pack_into("<II", self.sata_buf, 0x440, 0x4414034, 0x40000000+lba)
        self.check_failed_slot()

    def check_failed_slot(self):
        assert self.slot == 0 and not self.completed and self.c("readl", PORT+0x38) == 1
        assert self.c("readl", PORT+0x20) == 0x441 and self.sata_bytes() == self.sata_buf

    def resume(self):
        slot = self.slot
        assert slot == self.completed and self.sata_ready()
        if self.case == "sata-error":
            return self.resume_error()
        self.monitor_disk("resume parked")
        wait_for(lambda: self.c("readl", PORT+0x38) == 0, "SATA command still active")
        assert self.c("readl", PORT+0x10) == self.c("readl", ABAR+8) == 1
        assert self.c("readl", PORT+0x20) == 0x50
        struct.pack_into("<I", self.sata_buf, 32*slot+4, 512)
        struct.pack_into("<IIII", self.sata_buf, 0x440, 0x504034, 0x40000002+slot, 0, 0)
        off = PAGE+slot*512
        self.sata_buf[off:off+512] = (A, B)[slot]
        self.completed += 1
        self.slot = None

    def ack_plan(self, preliminary=False):
        status = 1 << 30 if not preliminary and self.case in ERROR_EVENTS else 1
        return [("writel", PORT+0x10, status), ("writel", ABAR+8, 1)]

    def ack(self, preliminary=False):
        for op in self.ack_plan(preliminary):
            self.c(*op)
        assert not self.c("readl", PORT+0x10) and not self.c("readl", ABAR+8)

    def storage_plan(self):
        release = []
        if self.case != "late-sata":
            self.level_count = 3
            release = [("writel", 0x52c, 2)]
            if self.case != "stuck-irq":
                release += self.ack_plan()
            if self.case == "short-count":
                release.append(("writel", MEM+4, 511))
        return [("writel", PORT+0x38, 1)], release

    def release_storage(self):
        assert self.slot == 0 and self.sata_ready()
        if self.case == "late-sata":
            return
        # Both EDU sources have dropped. Now SATA alone must cause
        # redelivery while USB MSI is still waiting for its lower priority.
        self.resume()
        assert self.held(2) and self.sources(0, 0)
        self.c("writel", 0x52c, 2)
        wait_for(lambda: self.held(3), "no SATA redelivery")
        assert self.pending() == {113} and not self.c("readl", 0x520)
        if self.case == "stuck-irq":
            return
        self.ack()
        if self.case == "short-count":
            self.c("writel", MEM+4, 511)

    def wait_for_usb(self):
        if self.case == "stuck-irq":
            wait_for(lambda: self.held(4), "unacknowledged SATA interrupt did not persist")
            return
        super().wait_for_usb()

    def check_invalid(self, case, drained):
        if case == "stuck-irq":
            assert self.held(4) and self.sources(0, 0) and self.pending() == {113}
            assert self.c("readl", PORT+0x10) == self.c("readl", ABAR+8) == 1
            assert self.sata_bytes() == self.sata_buf and self.disk_bytes() == self.cmd+self.events
            assert not self.c("readl", 0x520)
            self.reject(drained, 128)
            # Supervisor clears the actual source and delivers the waiting USB interrupt.
            self.level_count = 4
            self.q.plan = self.ack_plan() + [("writel", 0x52c, 4)]
            self.ack()
            self.c("writel", 0x52c, 4)
            super().wait_for_usb()
            assert not self.q.plan and self.guarded(False)
            self.reject(drained, 128)
            return
        if case in Shared.invalid_cases:
            assert self.sata_ready() and self.completed == 1
            return super().check_invalid(case, drained)
        assert self.disk_bytes() == self.cmd+self.events and self.c("readl", 0x520) == 1
        if case in ERROR_EVENTS:
            self.check_failed_slot()
            assert not self.c("readl", PORT+0x10) and not self.c("readl", ABAR+8)
        elif case == "late-sata":
            assert self.sata_ready() and self.slot == 0
            self.reject(drained, 128)
            self.complete_standalone()
        else:
            expected = self.sata_buf.copy()
            if case == "wrong-sata":
                expected[PAGE:PAGE+512] = B
            else:
                struct.pack_into("<I", expected, 4, 511)
            assert self.sata_bytes() == expected != self.sata_buf
        self.reject(drained, 128)

    def complete_standalone(self):
        assert not self.q.plan and not self.pending() and not self.pending("ISR")
        self.q.plan = self.ack_plan() + [("writel", 0x52c, self.level_count+1)]
        self.resume()
        self.level_count += 1
        wait_for(lambda: self.held(self.level_count), "standalone SATA interrupt missing")
        self.ack()
        self.c("writel", 0x52c, self.level_count)
        wait_for(lambda: self.c("readl", 0x530) == self.level_count, "SATA EOI missing")
        assert not self.q.plan and self.guarded(False) and not self.pending() and not self.pending("ISR")

    def second_read(self):
        assert not self.q.plan
        self.q.plan = [("writel", PORT+0x38, 2)]
        self.issue(1)
        super().second_read()
        self.complete_standalone()
        assert self.completed == 2 and self.disk_bytes() == self.cmd+self.events

    def challenge(self, case, drained):
        super().challenge(case, drained)
        assert self.sata_ready()


CASES = ("sata", "wrong-sata", "short-count", "late-sata", "stuck-irq", "sata-error", "wrong-sector", "bad-tag",
         "lost-ack", "block-tail", "old-dma", "disk-msi", "shared-msi")


def main(qemu, controller, *cases):
    if not __debug__:
        raise RuntimeError("assertions required")
    for case in cases or CASES:
        assert case in CASES
        run(qemu, controller, dual_image(controller), case, Dual)
        if cases:
            print("PASS", case)
    if not cases:
        print("PASS simultaneous four-level SATA and USB reads, private DMA, shared SATA redelivery")
        print("PASS wrong sectors, short count, bad USB tag, stuck IRQ and late SATA completion rejected")
        print("PASS backend read error and stuck SATA slot rejected with USB serviced")
        print("PASS storage after two owner losses, retired DMA and MSI challenges")


if __name__ == "__main__":
    main(*sys.argv[1:])
