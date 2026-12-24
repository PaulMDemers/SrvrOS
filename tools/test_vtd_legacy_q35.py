"""Drive the kernel PCI, PMM, DMA and VT-d cores with two disposable Q35 EDUs."""
import struct
import sys
import time

from test_pro112_isolation_q35 import BAR, CARD, OTHER, PAGE, PORT, REMAP, ROOT, VTD, Machine, PeerDMA, run, wait_for


class Domains(Machine, PeerDMA):
    aw, pages, dma_mask = 48, 14, (1 << 48)-1
    sources = (CARD, 0xe0)
    bars = (BAR, OTHER)
    addresses = ((1 << 39)+0x400000, 0x400000)

    def receive(self, low):
        self.owner.stdin.write(f"{int(low)}\n")
        self.owner.stdin.flush()
        top = 0x5000 if low else 0x5008
        old, new = bytearray(self.pages*PAGE), bytearray(self.pages*PAGE)
        for line in self.owner.stdout:
            op, *args = line.split()
            if op != "entry":
                assert line == "start 0\n"
                break
            off, a, b = args
            for image, word in ((old, a), (new, b)):
                struct.pack_into("<Q", image, int(off), int(word, 16))
        # Independent device view, including all otherwise empty pages.
        expect = bytearray(len(old))
        for off, value in ((0, ROOT+0x9001), (0x20, ROOT+0x4001),
                           (0x1000, 0x610001), (0x1008, 0x40200),
                           (0x1010, 0x710001), (0x1018, 0x400e0),
                           (0x4000, ROOT+0x5001), (0x4008, 0x102),
                           (top, ROOT+0x6003), (0x6000, ROOT+0x7003), (0x7010, ROOT+0x8003),
                           (0x8000, 0x100001), (0x8008, 0x101002),
                           (0x9e00, ROOT+0xa001), (0x9e08, 0x202),
                           (0xa000, ROOT+0xb003), (0xb000, ROOT+0xc003), (0xc010, ROOT+0xd003),
                           (0xd000, 0x102001), (0xd008, 0x103002)):
            struct.pack_into("<Q", expect, off, value)
        struct.pack_into("<8Q", expect, 0x2000, 0x11, 0, 0xd2, 0, 4, 0, 0x5149444e00000065, ROOT+0x3000)
        struct.pack_into("<8Q", expect, 0x2040, 0x20000010031, 0, 0x100e2, 0, 0x14, 0,
                         0x5149445200000065, ROOT+0x3040)
        assert old == expect
        self.clears = (0x1000, 0x4000, 0x1008, 0x4008, 0x8000, 0x8008, 0x7010, 0x6000, top)
        for off in self.clears:
            struct.pack_into("<Q", expect, off, 0)
        assert new == expect
        return old, new

    def answer(self, result, next_line):
        self.owner.stdin.write(f"{int(result)}\n")
        self.owner.stdin.flush()
        line = self.owner.stdout.readline()
        assert line.strip() == next_line, (line, next_line)

    def install(self, image):
        assert self.cfg(PORT, 0) == 0xc1b36
        self.cfg(PORT, 0x18, "l", 0x020200)
        self.cfg(PORT, 0x20, "l", 0xf000f000)
        self.cfg(PORT, 4, "w", 0x406)
        for n, src in enumerate(self.sources):
            assert self.cfg(src, 0) == 0x11e81234 and self.cfg(src, 0x40) == 0x800005
            self.cfg(src, 0x10, "l", self.bars[n])
            self.cfg(src, 4, "w", 0x402)
            self.cfg(src, 0x44, "l", REMAP+32*n)
            self.cfg(src, 0x4c, "w", 0)
        for off in range(0, len(image), PAGE):
            self.c("write", ROOT+off, PAGE, "0x"+image[off:off+PAGE].hex())
        assert self.image() == image and self.c("readl", VTD+0x1c) == 0
        for reg, value in ((0x20, ROOT), (0x18, 0x40000000), (0xb8, ROOT+PAGE+7),
                           (0x18, 0x01000000), (0x90, ROOT+2*PAGE), (0x18, 0x04000000),
                           (0x88, 64), (0x18, 0x06000000), (0x18, 0x86000000)):
            self.c("writel", VTD+reg, value)
        struct.pack_into("<I", image, 0x3000, 0x5149444e)
        assert self.verified(image, 64)

    def verified(self, image, tail):
        return (self.c("readl", VTD+0x1c) == 0xc7000000 and self.c("readl", VTD+0x34) == 0
                and self.c("readq", VTD+0x20) == ROOT and self.c("readq", VTD+0xb8) == ROOT+PAGE+7
                and self.c("readq", VTD+0x90) == ROOT+2*PAGE
                and self.c("readq", VTD+0x80) == self.c("readq", VTD+0x88) == tail
                and self.image() == image)

    def transfer(self, index, marker):
        bar, addr = self.bars[index], self.addresses[index]
        page = 0x100000+index*2*PAGE
        self.c("writeq", page, marker)
        self.c("writeq", page+PAGE, 0)
        self.q.dma(bar, addr)
        self.q.dma(bar, addr+PAGE, write=True)
        assert self.c("readq", page+PAGE) == marker and not self.c("readl", VTD+0x34)

    def invalidate(self, case, new):
        submitted = False
        polls = samples = 0
        acknowledged = case in ("revoked", "same-iova", "retired-msi", "delay")
        for line in self.owner.stdout:
            op, raw = line.split()
            value = int(raw)
            if op == "pinned":
                assert value == (2 if acknowledged else 4), (case, value)
                assert submitted == (case != "hidden")
                if case == "delay":
                    assert polls >= 4 and samples >= 4
                return
            if op == "lease":
                assert self.cfg(CARD, 4, "w") == 0x402 and self.cfg(CARD, 0x42, "w") == 0x80
                assert self.cfg(0xe0, 4, "w") == 0x406 and self.cfg(0xe0, 0x42, "w") == 0x81
                result = 1+int((time.monotonic()-self.start)*1000)
            elif op == "compare":
                assert value in (0, 1)
                result = self.image() == new
            elif op == "reg":
                assert value in (0x1c, 0x20, 0x24, 0x34, 0x80, 0x84, 0x88, 0x8c,
                                 0x90, 0x94, 0xb8, 0xbc)
                if value == 0x80 and submitted:
                    polls += 1
                    if case == "delay" and polls == 4:
                        self.c("writel", VTD+0x88, 128)
                result = self.c("readl", VTD+value)
            elif op == "notify":
                assert not submitted and value == 128 and self.verified(new, 64)
                submitted = True
                if case != "delay":
                    self.c("writel", VTD+0x88, value)
                struct.pack_into("<I", new, 0x3040, 0x51494452)
                if case == "late-change":
                    self.c("writeq", ROOT+0x1008, 0x40200)
                result = case != "lost-ack"
            elif op == "wait":
                assert value == ROOT+0x3040
                result = self.c("readl", value)
                if submitted:
                    samples += 1
                    if case == "delay" and samples <= 2:
                        result = 0
                    elif case == "wrong-token":
                        result = 0x5149444e
            else:
                raise RuntimeError(line)
            self.owner.stdin.write(f"{int(result)}\n")
            self.owner.stdin.flush()
        raise RuntimeError("missing kernel page-retirement result")

    def qualify(self, case):
        low = case == "same-iova"
        if low:
            self.addresses = (0x400000, 0x400000)
        old, new = self.receive(low)
        self.install(old)
        new[0x3000:0x3004] = old[0x3000:0x3004]
        for n, src in enumerate(self.sources):
            self.cfg(src, 0x42, "w", 0x81)
            self.cfg(src, 4, "w", 0x406)
            self.answer(True, "start 1" if not n else "stop 0")
        self.transfer(0, 0x12345678)
        self.transfer(1, 0x9abcdef0)
        assert self.c("readq", 0x101000) == 0x12345678
        self.c("writel", BAR+0x60, 1)
        assert self.pending() == {97}
        self.c("writel", BAR+0x64, 1)
        self.cfg(CARD, 0x42, "w", 0x80)
        self.cfg(CARD, 4, "w", 0x402)
        assert not self.c("readl", BAR+0x24) and not self.c("readq", BAR+0x98) & 1
        assert self.verified(old, 64)
        # The halted CPU deliberately retains the pending vector. This
        # exercise must service it before the broker may reclaim a page.
        self.service_old()
        self.answer(True, "stage 0")
        for off in self.clears:
            if off != 0x5008 or case != "hidden":
                self.c("writeq", ROOT+off, 0)
        ready = self.verified(new, 64)
        assert ready == (case != "hidden")
        self.owner.stdin.write("1\n")
        self.owner.stdin.flush()
        self.invalidate(case, new)
        self.transfer(1, 0xabcdef01)
        assert self.c("readq", 0x101000) == 0x12345678
        self.c("writel", OTHER+0x60, 1)
        wait_for(lambda: self.c("readl", 0x520) == 1, "missing surviving MSI")
        self.c("writel", OTHER+0x64, 1)
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "missing peer EOI")
        if case == "retired-msi":
            self.cfg(CARD, 4, "w", 0x406)
            self.msi(REMAP, 0, False)
            self.fault(0x22, 0)
            assert self.c("readl", 0x50c) == self.c("readl", 0x520) == 1
        if case in ("revoked", "same-iova"):
            # Negative challenge inside this disposable guest only.
            self.cfg(CARD, 4, "w", 0x406)
            self.q.dma(BAR, self.addresses[0]+PAGE, write=True)
            self.fault(2, self.addresses[0]+PAGE)
            assert self.c("readq", 0x101000) == 0x12345678

    def service_old(self):
        self.c("writel", 0x518, 1)
        wait_for(lambda: self.c("readl", 0x50c) == 1, "missing retiring MSI")
        wait_for(lambda: not self.pending() and not self.pending("ISR"), "missing retiring EOI")
        assert self.c("readl", 0x508) == 2


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("assertions required")
    for name in ("revoked", "same-iova", "hidden", "lost-ack", "retired-msi", "delay", "wrong-token", "late-change"):
        run(sys.argv[1], sys.argv[2], bytes(Domains.pages*PAGE), name, Domains)
        print("PASS kernel DMA and four-level Q35", name)
