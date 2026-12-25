"""External watchdog and read-only observations for disposable SrvrOS Q35 guests."""
from contextlib import nullcontext
import re
import signal
import socket
import struct
import subprocess
import threading
import time

import vtd_q35_smc as smc
from test_intel_peer_dma_q35 import PAGE, Qtest, VTD

# Observe a normal progress message. TCO is already armed before handoff.
# A missing final report must never prevent the independent timer firing.
SILENT = "distinct DMA payloads at identical IOVAs and two MSI handlers verified"
BARRIERS_LOST = "both DMA barriers unavailable, claim and ticket retained"
TCO = ("storage-tco-silent", "storage-tco-lost")
INHIBITED = "storage-tco-inhibited"
HALTS = {TCO[0]: (1, SILENT), TCO[1]: (1, BARRIERS_LOST),
         "storage-halt-silent": (1, SILENT),
         "storage-halt-drain": (0, "submitting drain, old tables retained, no storage writes"),
         "storage-halt-work": (1, "closing submission, final write busy, one storage flush complete"),
         "storage-halt-tail": (2, "submitting tail, peer busy, two storage flushes complete")}


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def ordered(log, markers):
    position = 0
    for marker in markers:
        text = "vtd-guest: " + marker
        require(log.count(text) == 1 and log.find(text) >= position, "missing, repeated or late " + marker)
        position = log.index(text) + len(text)
    require("vtd-guest: refused" not in log and "vtd-guest: result=fail" not in log, "guest refused")


def halted(log, flushed, message):
    markers = ["cold remapper verified twice", "adjacent root and IRTA", "nine PCI functions reserved"]
    if flushed:
        markers += ["fresh global read and write drain", "released predecessor replaced once",
                    "four-level translation", "storage phase 0"]
        if message != SILENT:
            markers.append("distinct DMA payloads")
    if flushed == 2:
        markers += ["accepted write retired", "storage phase 1"]
    if message == SILENT:
        require(flushed == 1, "wrong silent recovery image")
    ordered(log, markers + [message])
    rows = [line for line in log.splitlines() if "vtd-guest:" in line]
    reports = sum(log.count("vtd-guest: "+m) for _, m in HALTS.values() if m != SILENT)
    require(rows[-1] == "vtd-guest: " + message and reports == int(message != SILENT) and
            log.count("vtd-guest: storage phase") == flushed and
            log.count("vtd-guest: four-level translation") == int(bool(flushed)) and
            not any("vtd-guest: "+s in log for s in ("result=", "selective invalidation", "uncertain invalidation")),
            "unexpected progress around halt")


def disks(sata, usb, flushed):
    for n, path in enumerate((sata, usb)):
        expected = bytearray((8 if n else 16)*1024*1024)
        expected[2048:2560] = bytes((n*51+i*17+23)&255 for i in range(512))
        for phase in range(3 if n else flushed):
            offset = 4096+phase*512
            expected[offset:offset+512] = bytes(((i*31+phase+113 if n else i*73+phase+17) & 255)
                                                for i in range(512))
        require(path.read_bytes() == expected, "unexpected disk bytes in " + path.name)


def tables(image, base, retired):
    # Reconstruct every non-leaf word independently. Until retirement
    # the fourth domain and its interrupt must still be present.
    expected = bytearray(21*PAGE)

    def put(offset, *values):
        struct.pack_into("<"+"Q"*len(values), expected, offset, *values)

    put(0, base+4*PAGE+1)
    put(PAGE+16, (98 << 16)+1, (1 << 18)+0x38)
    if not retired:
        put(PAGE, (97 << 16)+1, (1 << 18)+0x30)
    for n, (context, iotlb, irq, token) in enumerate(((0x11, 0xd2, 4, 0x5149444e),
                                                     (0x3000010031, 0x100e2, 0x14, 0x51494452))):
        wait = 3*PAGE+64*n
        put(2*PAGE+64*n, context, 0, iotlb, 0, irq, 0, (token << 32)+0x65, base+wait)
        if not n or retired:
            put(wait, token)
    used = set(range(base, base+len(expected), PAGE))
    for domain, source, pages in ((1, 0x30, 2), (2, 0x38, 2), (3, 0xfa, 4), (4, 0xa0, 64)):
        if domain == 1 and retired:
            continue
        top = (1+4*domain)*PAGE
        put(4*PAGE+16*source, base+top+1, (domain << 8)+2)
        put(top, base+top+PAGE+3)
        put(top+PAGE, base+top+2*PAGE+3)
        put(top+2*PAGE+16, base+top+3*PAGE+3)
        for n in range(pages):
            off = top+3*PAGE+8*n
            word, = struct.unpack_from("<Q", image, off)
            pa = word & -PAGE
            require(word-pa == (n+1 if domain <= 2 else 3) and 0 < pa < 0x20000000 and pa not in used,
                    "unexpected leaf permissions, address or alias")
            used.add(pa)
            put(off, word)
    require(image == expected, "unexpected hardware table, descriptor or completion")


def observe(q, flushed):
    active = bool(flushed)

    def reg(offset, expected):
        value = q.command("readl", VTD+offset)
        require(value == expected, f"VT-d {offset:#x} got {value:#x}, expected {expected:#x}")

    status = 0xc7000000 if active else 0x41000000
    reg(0x1c, status)
    reg(0x34, 0)
    rt = q.command("readq", VTD+0x20)
    base = rt if active else rt-PAGE
    size = (21 if active else 2)*PAGE
    require(0 < base < 0x20000000-size and not base % PAGE, "invalid guest arena")
    require(q.command("readq", VTD+0xb8) == base+(PAGE if active else 0)+7, "unexpected IRTA")
    for offset in (0x80, 0x88, 0x90):
        expected = (base+2*PAGE if offset == 0x90 else flushed*64) if active else 0
        require(q.command("readq", VTD+offset) == expected, "unexpected queue state")
    image = q.command("read", base, size).to_bytes(size, "big")
    if active:
        tables(image, base, flushed == 2)
    else:
        reg(0x2c, 0x28000000)
        reg(0xfc, 0x12030000)
        require(not any(image), "old tables changed")
    reg(0x34, 0)
    reg(0x1c, status)
    return base, image


def silent_submission(q, bar, start):
    # Only the QEMU EDU model exposes these registers. Witness the read
    # with the outside timer already running, then the write before it
    # completes. A later pending bit alone is insufficient.
    for direction, source, target in ((1, 0x400008, 0x40000), (7, 0x40000, 0x401008)):
        while q.command("readq", bar+0x98) != direction:
            require(time.monotonic()-start < 0.75, "missing silent DMA phase")
            time.sleep(0.002)
        require(q.command("readq", bar+0x80) == source and q.command("readq", bar+0x88) == target and
                q.command("readq", bar+0x90) == 8 and q.command("readq", bar+0x98) == direction and
                time.monotonic()-start < 0.75, "wrong silent DMA command")


def supervise(args, folder, case):
    # For TCO runs only the emulated chipset can produce a successful
    # stop. Observe both submissions starting at normal progress, never
    # wait for the loss report to start a timer.
    model = smc.Controller(case) if case in smc.CASES else None
    if model:
        flushed, message = 1, BARRIERS_LOST if case == "storage-smc-lost" else SILENT
    else:
        flushed, message = HALTS[case]
    chipset = case in TCO
    checkpoint = SILENT if chipset or model else message
    channel = folder/"supervisor.sock"
    path = folder/"serial"
    args = [*args, "-qtest", f"unix:{channel},server=on,wait=off", "-qtest-log", "/dev/null"]
    with (model or nullcontext(), path.open("wb") as out,
          subprocess.Popen(args, stdout=out, stderr=subprocess.STDOUT,
                           pass_fds=model.attach(args) if model else ()) as vm):
        deadline = time.monotonic()+50
        watchdog = None
        try:
            if model:
                model.serve(vm)
                if case in smc.REFUSAL:
                    model.verify(vm.wait(timeout=9))
                    log = path.read_text(errors="replace").replace("\r", "")
                    markers = ["cold remapper verified twice", smc.REFUSAL[case]]
                    if case != "storage-smc-ack":
                        markers.append("result=pass")
                    ordered(log, markers)
                    require(log.rstrip().endswith(markers[-1]), "unexpected work after SMC refusal")
                    return log, None
            while ("vtd-guest: "+checkpoint).encode() not in path.read_bytes():
                require(vm.poll() is None and time.monotonic() < deadline, "guest missed halt checkpoint")
                time.sleep(0.01)
            start = time.monotonic()
            if not chipset and not model:
                watchdog = threading.Timer(1.5, vm.kill)
                watchdog.start()
            with socket.socket(socket.AF_UNIX) as conn:
                conn.settimeout(1)
                conn.connect(str(channel))
                with conn.makefile("rwb") as stream:
                    q = Qtest(stream)
                    # No reply is expected from the guest. Check queue
                    # progress or register completion on the unit itself.
                    reg, value = (0x80, 64*flushed) if flushed else (0xfc, 0x12030000)
                    while q.command("readl", VTD+reg) != value:
                        require(time.monotonic()-start < 0.75, "no independent completion")
                        time.sleep(0.005)
                    first = observe(q, flushed)
                    if flushed == 1:
                        # Compare the original output page before and after
                        # the write. Both BARs are private to this Q35.
                        bars = re.findall(r"source=0x0*30 id=0x0*11e81234 command=0x0*7 BAR0=(0x[0-9a-f]+)",
                                          path.read_text(errors="replace"))
                        require(len(bars) == 1 and int(bars[0], 16) in (0x81000000, 0x81100000),
                                "missing EDU BAR")
                        bar = int(bars[0], 16)
                        if checkpoint == SILENT:
                            silent_submission(q, bar, start)
                            require(first == observe(q, flushed), "tables changed across silent submission")
                        offset = 8*PAGE+8
                        output = int.from_bytes(first[1][offset:offset+8], "little") & -PAGE
                        require(q.command("readq", bar+0x98) & 1 and not q.command("readl", bar+0x24)
                                and not q.command("readq", output+8), "missed outstanding DMA")
                    time.sleep(0.25)
                    require(first == observe(q, flushed), "table change during CPU halt")
                    if flushed == 1:
                        require(not q.command("readq", bar+0x98) & 1 and q.command("readl", bar+0x24) == 0x100 and
                                q.command("readq", output) == 0x636f707900 and
                                q.command("readq", output+8) == 0x7361666500,
                                "missing late device write")
                        if checkpoint == SILENT:
                            # Never pet the watchdog or acknowledge the interrupt.
                            checks = 0
                            while time.monotonic()-start < 1.1:
                                require(first == observe(q, flushed) and q.command("readl", bar+0x24) == 0x100
                                        and q.command("readq", output+8) == 0x7361666500,
                                        "lost containment before watchdog")
                                checks += 1
                                time.sleep(0.05)
                            require(checks >= 3, "insufficient post-completion observations")
                            print(f"Observed pending read and write, pending MSI and {checks} late arena checks")
            status = vm.wait(timeout=8 if chipset or model else 3)
            elapsed = time.monotonic()-start
            if model:
                model.verify(status)
            elif chipset:
                require(status == 0 and 2.4 <= elapsed < 8, "missing or late chipset poweroff")
                print(f"Observed ICH9 exit {case} after {elapsed:.3f}s, checking watchdog trace")
            else:
                require(status == -signal.SIGKILL and 1.5 <= elapsed < 3, "missing or late outside stop")
            log = path.read_text(errors="replace").replace("\r", "")
            halted(log, flushed, message)
            if not chipset and not model:
                print(f"PASS external containment {case} after {elapsed:.3f}s, both VT-d images verified")
            return log, first
        except Exception:
            print(path.read_text(errors="replace")[-1600:])
            raise
        finally:
            if watchdog:
                watchdog.cancel()
                watchdog.join()
            if vm.poll() is None:
                vm.kill()
                vm.wait(timeout=3)
