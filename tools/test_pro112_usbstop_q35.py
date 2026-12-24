"""Exercise a polled xHCI event through terminal halt on a disposable Q35."""
import struct
import subprocess
import sys
import time

from test_pro112_isolation_q35 import CARD, CMD, EVT, PAGE, PORT, USB, VTD, XBAR, UsbMachine, run


class PollingStop(UsbMachine):
    def qualify(self, case):
        self.setup()
        command, _ = self.prepare_usb(case)
        self.start_usb(CMD, EVT)
        fence = case == "poll-fence"
        if fence:
            self.cfg(USB, 0x72, "w", 0x88)
            self.cfg(USB, 4, "w", 6)
            peers = [self.cfg(dev, 4) for dev in (PORT, CARD)]
        before = self.pending()
        assert 97 not in before
        # This VM has no ports changing, so USBSTS.PCD stays zero.
        # Use the same three terminal stores as the Pro profile.
        stores = [
            ("writel", XBAR+0x40, 1), ("writel", XBAR+0x1020, 0),
            ("writel", XBAR+0x2000, 0), ("writeq", XBAR+0x1038, EVT+16+8),
            ("writel", XBAR+0x40, 0), ("writel", XBAR+0x44, 8),
            ("writel", XBAR+0x1020, 1),
        ]
        self.q.plan = list(stores)
        if fence:
            self.q.plan.append(("outw", 0xcfc, 2))
        self.q.sealed = True

        def check(run, status, iman, dequeue):
            for _ in range(2):
                assert self.c("readl", XBAR+0x40) == run
                assert self.c("readl", XBAR+0x44) == status
                assert self.c("readl", XBAR+0x1020) == iman
                assert self.c("readq", XBAR+0x1038) == dequeue
            assert self.pending() == before and not self.q.lost
            assert self.image() == self.images[1] and self.c("readl", VTD+0x34) == 0

        self.c(*stores[0])
        self.c(*stores[1])
        check(1, 0, 0, EVT)
        self.c(*stores[2])
        completion = struct.pack("<QII", CMD, 1 << 24, 33 << 10 | 1)
        expected = command + completion.ljust(PAGE, b"\0")
        assert self.data() == expected
        check(1, 8, 1, EVT+8)
        self.c(*stores[3])
        check(1, 8, 1, EVT+16)
        self.c(*stores[4])
        check(0, 9, 1, EVT+16)
        self.c(*stores[5])
        check(0, 1, 1, EVT+16)
        self.c(*stores[6])
        for i in range(6):
            if i:
                time.sleep(.01)
            check(0, 1, 0, EVT+16)
            assert self.data() == expected
        if fence:
            command_status = self.cfg(USB, 4)
            assert command_status & 0xffff == 6
            self.cfg(USB, 4, "w", 2)
            for i in range(6):
                if i:
                    time.sleep(.01)
                assert self.cfg(USB, 4) == command_status & ~4
                assert self.cfg(USB, 0x72, "w") == 0x88
                assert [self.cfg(dev, 4) for dev in (PORT, CARD)] == peers
                check(0, 1, 0, EVT+16)
                assert self.data() == expected
            print("PASS USB Command 6 to 2 after halt, peer commands, status and both DMA pages unchanged")
        assert not self.q.plan
        print("PASS polling left IP pending, halt preserved IP, EINT then IP cleared, six stable checks")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("assertions required")
    qemu, controller = sys.argv[1:]
    image = subprocess.check_output([controller, "--usb-pages"])
    for case in ("poll-stop", "poll-fence"):
        run(qemu, controller, image, case, PollingStop)
