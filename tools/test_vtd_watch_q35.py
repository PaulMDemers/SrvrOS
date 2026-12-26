"""Observe a dedicated AP deny a pending EDU write in a disposable VM."""
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

import vtd_q35_level as level
from desktop_foundation_smoke import QMP
from test_vtd_kernel_q35 import prepare
from vtd_q35_supervisor import ordered, require
from vtd_q35_trace import addresses, descriptors, enable, msi, pci, reg


CASES = ("silent", "late", "lost", "clean", "missing", "fault", "trap-live", "trap-tail",
         "msi", "msi-stop", "msi-lost", "msi-silent") + level.CASES
HALTED = ("silent", "msi-silent") + level.HALTED


def observe_stall(process, folder, kernel, case):
    # CPU0 never sends a message from the test site. Inspect its state
    # externally after CPU1 has seen the denied DMA and checked memory.
    ap = folder/"ap"
    end = time.monotonic()+40
    while not ap.exists() or not ap.read_bytes().endswith(b"CPU1 terminal\n"):
        require(process.poll() is None and time.monotonic() < end, "no CPU1 result")
        time.sleep(.02)
    symbols = subprocess.check_output(["nm", kernel], text=True)
    label = "watched_irq_halted" if case == "level-no-eoi" else "watched_cpu0_halted"
    site, = re.findall(r"^([0-9a-f]+) T "+label+"$", symbols, re.M)
    qmp = QMP(folder/"qmp")
    try:
        for _ in range(2):
            regs = qmp.call("human-monitor-command", {"command-line": "info registers", "cpu-index": 0})
            flags = re.search(r"RFL=([0-9a-f]+)", regs)
            require("HLT=1" in regs and "RIP="+site in regs and flags and not int(flags[1], 16)&512,
                    "CPU0 not halted with IRQs off at "+label+": "+regs[:650])
            if case in level.HALTED:
                lapic = qmp.call("human-monitor-command", {"command-line": "info lapic", "cpu-index": 0})
                pic = qmp.call("human-monitor-command", {"command-line": "info pic"})
                level.check_halt(case, lapic, pic)
            time.sleep(.01)
        qmp.call("quit")
    finally:
        qmp.stream.close()
        qmp.sock.close()


def verify(case, log, ap, trace):
    require(case in CASES, "unknown watch test")
    refused = case in ("missing", "fault")
    markers = ["cold remapper verified twice", "four-level translation"]
    replies = []
    root, *buffers = addresses(log, "root in0 out0 in1 out1")
    require(all(0 < p < 0x20000000 and not p%4096 for p in [root, *buffers]) and
            len(set(buffers)) == 4 and all(p < root or p >= root+21*4096 for p in buffers), "overlap")
    # Include the cold PCI fence and both masked MSI messages, so a
    # transient bus-master grant before translation also fails the case.
    events = [pci(i, 4, 0x402 if i in (3, 4) else 0x403) for i in (0, 1, 2, 3, 4, 6, 7, 8)]
    if case in level.CASES:
        events = level.fence(events)
    for i in (3, 4):
        events += [pci(i, 0x44, 0xfee00010+32*(i-3)), pci(i, 0x48, 0), pci(i, 0x4c, 0)]
    events += [reg(0x20, root), reg(0x18, 0x40000000), reg(0xb8, root+4096+7), reg(0x18, 0x1000000),
              reg(0x90, root+8192), reg(0x18, 0x4000000), reg(0x88, 64), *descriptors(root, False),
              reg(0x18, 0x6000000), "vtd_ir_enable enable 1", reg(0x18, 0x86000000), "vtd_dmar_enable enable 1"]
    if case in level.CASES:
        events += level.setup()
        markers.append("two INTx owners pinned on GSI 22, no peer bus mastering")
    if refused:
        markers.append("supervisor unavailable, both masters off")
    else:
        markers += ["CPU1 online before DMA grant", "primed both domains"]
        replies.append("CPU1 ready")
        watched_msi = case.startswith("msi")
        if watched_msi:
            events.append(pci(3, 0x42, 0x81))
        events += [pci(3, 4, 0x406), pci(4, 0x42, 0x81), pci(4, 4, 0x406)]

        def dma(i):
            return (f"vtd_dmar_translate dev 00:0{6+i//2}.00 iova {0x400000+4096*(i%2):#x} "
                    f"-> gpa {buffers[i]:#x} mask 0xfff")

        events += [dma(0), dma(2), dma(1)]
        if watched_msi:
            events += msi(0)
        events += [dma(3), *msi(1), dma(0)]
        if case in level.CASES:
            events += level.pending(case)
        if case in level.RECOVERY:
            markers.append("peers serviced while sealed with one pending write")
            events += ["servicing", level.HIGH, level.LOW, *level.EOI, "idle", *level.pending(case)]
            batch = descriptors(root, True)
            if case == "level-timeout":
                replies += ["CPU1 invalidation confirmed", "CPU1 saw fault for 00:06.0, destination unchanged"]
                markers.append("recovery deadline expired, CPU1 denied pending write")
            else:
                replies.append("CPU1 closed without revocation")
                events += [dma(1), pci(3, 4, 0x402)]
                markers.append("lost retirement reply, no retry or release" if case == "level-retain"
                               else "target detached and both pages released with shared IRQ pending")
            events += [reg(0x88, 112), batch[0], batch[1], batch[3]]
            if case == "level-timeout":
                events += ["vtd_dmar_fault sid 0x30 fault 2 addr 0x401008 write 1",
                           "vtd_dmar_fault sid 0x30 fault 2 addr 0x40100c write 1"]
            events += level.finish(case, markers) + [dma(2), dma(3), *msi(1)]
            markers.append("peer DMA and MSI verified after recovery")
        elif case in ("clean", "level-clean"):
            events.append(pci(3, 4, 0x402))
            if case == "level-clean":
                events += level.finish(case, markers)
            replies.append("CPU1 closed without revocation")
            markers.append("closure acknowledged, no tail advance")
        elif case in ("trap-live", "trap-tail"):
            if case == "trap-tail":
                batch = descriptors(root, True)
                events += [reg(0x88, 112), batch[0], batch[1], batch[3]]
            when = "while live" if case == "trap-live" else "after tail"
            markers += [f"CPU1 trapped {when}, PCI stopped pending write without replay",
                        "late CPU0 quarantined, both pages pinned, peer DMA and MSI verified"]
            events += [pci(3, 4, 0x402), dma(2), dma(3), *msi(1)]
        else:
            replies += ["CPU1 uncertain, no retry" if case in ("lost", "msi-lost", "level-lost") else "CPU1 invalidation confirmed",
                        "CPU1 saw fault for 00:06.0, destination unchanged"]
            # A polled requester has no interrupt entry to invalidate.
            batch = descriptors(root, True)
            if watched_msi:
                events += [*msi(0), reg(0x88, 128), *batch]
            else:
                events += [reg(0x88, 112), batch[0], batch[1], batch[3]]
            events += ["vtd_dmar_fault sid 0x30 fault 2 addr 0x401008 write 1",
                       "vtd_dmar_fault sid 0x30 fault 2 addr 0x40100c write 1"]
            if case in HALTED:
                replies.append("CPU1 terminal")
                require("vtd-guest: result=" not in log, "unexpected BSP result")
            else:
                if case in level.CASES:
                    events += level.finish(case, markers)
                if case == "msi-stop":
                    markers.append("CPU0 requested stop during pending write")
                if watched_msi:
                    markers.append("pending MSI acknowledged without target callback, vector retained")
                markers.append("late CPU0 quarantined, both pages pinned, peer DMA and MSI verified")
                events += [dma(2), dma(3), *msi(1)]
    if case not in HALTED:
        markers.append("result=pass")
    ordered(log, markers)
    require(ap.splitlines() == replies, "wrong AP receipt")
    lines = trace.splitlines()
    require(lines.count(events[0]) == 1, "missing or duplicate fence")
    lines = lines[lines.index(events[0]):]
    if case in level.CASES:
        lines = list(level.relevant(lines))
    if lines != events:
        pos = next((i for i, pair in enumerate(zip(lines, events)) if pair[0] != pair[1]),
                   min(len(lines), len(events)))
        raise RuntimeError(f"trace diverged at {pos}, expected {events[pos:pos+2]}, observed {lines[pos:pos+2]}")


def trial(qemu, kernel, case):
    require(case in CASES, "unknown watch test")
    with TemporaryDirectory(prefix="vtd-watch-") as tmp:
        folder = Path(tmp)
        args = prepare(folder, qemu, kernel, Path(os.getenv("OVMF_DIR", "/usr/share/OVMF")), "watch-"+case)
        args[args.index("-smp")+1] = "1" if case == "missing" else "2"
        args += ["-debugcon", "file:"+str(folder/"ap"), "-qmp", f"unix:{folder}/qmp,server=on,wait=off"]
        enable(args, folder)
        if case in level.CASES:
            level.configure(args, folder)
        with (folder/"console").open("wb") as output:
            p = subprocess.Popen(args, stdout=output, stderr=subprocess.STDOUT)
            try:
                if case in HALTED:
                    observe_stall(p, folder, kernel, case)
                rc = p.wait(timeout=45)
                log = (folder/"console").read_text(errors="replace")
                require(rc == (0 if case in HALTED else 33), f"exit {rc}")
                verify(case, log, (folder/"ap").read_text(), (folder/"trace").read_text())
            except BaseException:
                print((folder/"console").read_text(errors="replace")[-950:])
                raise
            finally:
                if p.poll() is None:
                    p.kill()
                    p.wait()
    print("PASS Q35 device watch", case, flush=True)


if __name__ == "__main__":
    for name in sys.argv[3:] or CASES:
        trial(sys.argv[1], sys.argv[2], name)
