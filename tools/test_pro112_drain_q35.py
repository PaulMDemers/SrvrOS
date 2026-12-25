"""Exercise the register interface on a disposable Q35 with no assigned device."""
import sys
import time

from test_intel_peer_dma_q35 import EDU_BUFFER, wait_for
from test_pro112_isolation_q35 import CARD, MARKER, OTHER, PAGE, PORT, RAM, VTD, Machine, run


EXTRA = 0xb0000000


def transfer(bar, address, read):
    source, target = (address, EDU_BUFFER) if read else (EDU_BUFFER, address)
    return [("writeq", bar+off, value) for off, value in
            ((0x80, source), (0x88, target), (0x90, 8), (0x98, 1 if read else 3))]


class Drain(Machine):
    def qualify(self, case):
        replay = case.startswith("inherited-")
        case = case.removeprefix("inherited-")
        self.setup()
        root = 0x1800000
        self.c("writeq", VTD+0x20, root)
        self.c("writeq", VTD+0xb8, root+PAGE+7)
        self.c("writel", VTD+0x18, 0x41000000)
        assert self.c("readl", VTD+0x1c) == 0x41000000
        high = VTD + 0xfc
        write = ("writel", high, 0x90030000)
        if replay:
            # Build the inherited values with real VM commands before sealing.
            self.c("writel", VTD+0x2c, 0xa0000000)
            self.c("writel", high, 0x90000003)
            assert self.c("readq", VTD+0x28) == 0x2800000000000000
            assert self.c("readq", high-4) == 0x1200000300000000
        context = self.c("readq", VTD+0x28)
        if case == "stale":
            self.c(*write)
            assert self.c("readl", high) == 0x12030000
        # Exercise real peer reads and writes on each side. This cannot
        # model posted traffic queued inside a physical root complex.
        self.cfg(0xe0, 4, "w", 6)

        def peer(marker):
            self.c("writeq", RAM, marker)
            self.q.dma(OTHER, RAM)
            self.c("writeq", RAM, 0)
            self.q.dma(OTHER, RAM, write=True)
            assert self.c("readq", RAM) == marker
            self.intx(True, OTHER)

        peer(MARKER)
        devices = [CARD, PORT, 0xe0]
        dual = self.shared_storage
        if dual:
            # A second independent bus master writes while the first reads.
            assert self.cfg(0xe1, 0) == 0x11e81234
            self.cfg(0xe1, 0x10, "l", EXTRA)
            self.cfg(0xe1, 4, "w", 6)
            devices.append(0xe1)
            self.c("writeq", RAM+24, MARKER ^ 0x51)
            self.q.dma(EXTRA, RAM+24)
            self.c("writeq", RAM+24, 0)
            self.intx(True, EXTRA)
        commands = [self.cfg(d, 4) for d in devices]
        pending = self.pending()
        original = self.c("read", root, 2*PAGE)
        # Leave work in the endpoint across the actual IVT/IAIG edge.
        # A root-complex completion must never substitute for this
        # independent device-side completion and payload check.
        inflight = dual or case in ("read", "write", "blocked-write")
        read = dual or case == "read"
        marker = MARKER ^ 0x17
        self.c("writeq", RAM+8, marker if read else 0)
        self.c("writeq", RAM+16, 0)
        work = transfer(OTHER, RAM+8, read) if inflight else []
        if dual:
            work += transfer(EXTRA, RAM+24, False)
        bars = (OTHER, EXTRA) if dual else (OTHER,)
        self.q.plan = [] if case == "stale" else work + [write]
        self.q.sealed = True
        submitted = blocked = False
        polls = 0
        for line in self.owner.stdout:
            op, *fields = line.split()
            if op == "done":
                ok, attempts, seen, _ = map(int, fields)
                assert ok == (case in ("normal", "delayed", "read", "write")), (case, line)
                assert attempts == int(submitted) == int(case != "stale")
                if case == "delayed":
                    assert seen == 4
                break
            off, value = (int(x, 16) for x in fields)
            if op == "replay":
                answer = int(replay)
            elif op == "guard":
                assert not self.q.lost and [self.cfg(d, 4) for d in devices] == commands
                answer = time.monotonic_ns()//1000
                if submitted and case == "lost":
                    answer = 0
            elif op == "read":
                assert off in (0, 8, 12, 16, 20, 28, 32, 36, 40, 44, 52,
                               128, 132, 136, 140, 144, 148, 184, 188, 248, 252)
                answer = self.c("readl", VTD+off)
                if submitted and off == 252:
                    polls += 1
                    if case == "delayed" and polls <= 3:
                        answer = 0x90030000
                    elif case == "wrong":
                        answer ^= 0x2000000
            else:
                assert op == "write" and not submitted and ("writel", VTD+off, value) == write
                if inflight:
                    for command in work:
                        self.c(*command)
                    assert all(self.c("readq", bar+0x98) & 1 for bar in bars)
                self.c(*write)
                submitted = True
                if inflight:
                    assert self.c("readq", high-4) == 0x1203000000000000
                    assert all(self.c("readq", bar+0x98) & 1 for bar in bars)
                    assert self.c("readq", RAM+8) == (marker if read else 0)
                    if dual:
                        assert self.c("readq", RAM+24) == 0
                if case in ("blocked", "blocked-write"):
                    self.abort_blocked_owner()
                    blocked = True
                    break
                answer = int(case != "lost-ack")
            self.owner.stdin.write(f"{answer:x}\n")
            self.owner.stdin.flush()
        else:
            raise AssertionError("missing drain result")
        assert not self.q.lost and not self.q.plan and blocked == (case in ("blocked", "blocked-write"))
        assert self.c("readq", high-4) == 0x1203000000000000
        assert self.c("readq", VTD+0x28) == context
        assert self.c("readl", VTD+28) == 0x41000000 and not self.c("readl", VTD+52)
        assert self.c("readq", VTD+32) == root and self.c("readq", VTD+184) == root+PAGE+7
        assert self.c("read", root, 2*PAGE) == original and self.pending() == pending
        assert [self.cfg(d, 4) for d in devices] == commands
        if inflight:
            for bar in bars:
                wait_for(lambda: not self.c("readq", bar+0x98) & 1, "peer remained busy")
            if dual:
                assert self.c("readq", RAM+24) == MARKER ^ 0x51
                self.q.plan = [("writel", EXTRA+off, 1) for off in (0x60, 0x64)]
                self.intx(True, EXTRA)
                assert not self.q.plan and not self.q.lost
            if read:
                self.q.plan = transfer(OTHER, RAM+16, False)
                self.q.dma(OTHER, RAM+16, write=True)
                assert self.c("readq", RAM+16) == marker
            assert self.c("readq", RAM+8) == (marker if read else MARKER)
            assert not self.q.plan and not self.q.lost and not self.c("readl", VTD+52)
            assert self.c("read", root, 2*PAGE) == original and self.pending() == pending
            assert [self.cfg(d, 4) for d in devices] == commands
        self.q.sealed = False
        peer(MARKER ^ 1)
        print("PASS register drain", "inherited" if replay else "default",
              "concurrent" if dual else "single", case, "peer DMA and shared INTx preserved")


class Concurrent(Drain):
    shared_storage = True  # Ask the common harness for a second peer at 1c.1.


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("assertions required")
    for case in ("normal", "delayed", "lost", "lost-ack", "blocked"):
        run(sys.argv[1], sys.argv[2], bytes(4*PAGE), "inherited-"+case, Concurrent)
    for case in ("normal", "delayed", "stale", "wrong", "lost", "lost-ack", "blocked",
                 "read", "write", "blocked-write"):
        for prefix in ("", "inherited-"):
            run(sys.argv[1], sys.argv[2], bytes(4*PAGE), prefix+case, Drain)
