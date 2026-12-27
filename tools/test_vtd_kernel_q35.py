"""Boot a separate SrvrOS diagnostic in a disposable, single-CPU Q35."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import vtd_q35_smc as smc
import vtd_q35_supervisor as supervisor
import vtd_q35_trace as trace


REJECTIONS = {"storage-stale": "stale drain refused before submission",
              "storage-unreleased": "missing release refused before submission",
              "storage-claim-loss": "lost claim refused before submission",
              "storage-drain-lost": "lost drain reply quarantined without retry"}
HELD = ("storage-exclusive", "storage-tail-lost")
FAULT_CASES = ("cutoff-read", "cutoff-vtd")
CASES = ("cutoff-pci", *FAULT_CASES, "inventory", "domains", "missing-receipt", "retire", "lost-ack", "hidden", "storage", "storage-lost", "storage-extra",
         "loaded", "inactive-queue", "storage-refused", "storage-interrupted", "storage-drift", "storage-released",
         "storage-master", "storage-intx", "storage-msi", *REJECTIONS, *HELD, supervisor.INHIBITED, *supervisor.HALTS, *smc.CASES)


def prepare(folder, qemu, kernel, ovmf, case):
    disk = folder/"boot.fat"
    config = folder/"limine.conf"
    config.write_text("timeout: 0\n\n/SrvrOS VT-d\n    protocol: limine\n"
                      f"    path: boot():/srvros.elf\n    cmdline: srvros.vtd-test={case}\n")
    with disk.open("wb") as stream:
        stream.truncate(64*1024*1024)
    for args in (["mkfs.fat", "-F", "32", disk], ["mmd", "-i", disk, "::/EFI", "::/EFI/BOOT"],
                 ["mcopy", "-i", disk, "build/limine-binary/BOOTX64.EFI", "::/EFI/BOOT/BOOTX64.EFI"],
                 ["mcopy", "-i", disk, config, kernel, "::/"]):
        subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
    shutil.copyfile(ovmf/"OVMF_VARS_4M.fd", folder/"vars")
    return [qemu, "-machine", "q35,accel=tcg", "-cpu", "max", "-smp", "1", "-m", "512M",
            "-nodefaults", "-no-reboot", "-display", "none", "-nic", "none", "-serial", "stdio",
            "-device", "VGA,addr=1", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
            "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf}/OVMF_CODE_4M.fd",
            "-drive", f"if=pflash,format=raw,file={folder}/vars",
            "-drive", f"if=none,id=boot,file={disk},format=raw,snapshot=on",
            "-device", "virtio-blk-pci,drive=boot,addr=5",
            "-device", "intel-iommu,intremap=on,aw-bits=48",
            "-device", "edu,addr=6,dma_mask=0xffffffff", "-device", "edu,addr=7,dma_mask=0xffffffff"]


def trial(qemu, kernel, case):
    if case not in CASES:
        raise ValueError(case)
    ovmf = Path(os.getenv("OVMF_DIR", "/usr/share/OVMF"))
    with tempfile.TemporaryDirectory(prefix="vtd-kernel-") as temporary:
        folder = Path(temporary)
        args = prepare(folder, qemu, kernel, ovmf, case)
        if case.startswith("storage"):
            sata, usb = folder/"sata.raw", folder/"usb.raw"
            for n, path in enumerate((sata, usb)):
                with path.open("wb") as stream:
                    stream.truncate((16 if not n else 8)*1024*1024)
                    stream.seek(2048)
                    stream.write(bytes((n*51+i*17+23)&255 for i in range(512)))
                    if n:
                        stream.seek(4096)
                        for phase in range(3):
                            stream.write(bytes((i*31+phase+113)&255 for i in range(512)))
            devices = ["-drive", f"if=none,id=sata,file={sata},format=raw",
                         "-device", "ide-hd,drive=sata,bus=ide.0",
                         "-device", "qemu-xhci,addr=14,msi=off,msix=off",
                         "-drive", f"if=none,id=usb,file={usb},format=raw,readonly=on",
                         "-device", "usb-storage,drive=usb"]
            args.extend(devices)
            if case == "storage-extra":
                other = folder/"other.raw"
                shutil.copyfile(sata, other)
                args.extend(["-drive", f"if=none,id=other,file={other},format=raw",
                             "-device", "ide-hd,drive=other,bus=ide.1"])
        tco = case in supervisor.TCO or case == supervisor.INHIBITED
        if tco:
            inhibited = "on" if case == supervisor.INHIBITED else "off"
            args.extend(["-global", "ICH9-LPC.enable_tco=on", "-global", "ICH9-LPC.noreboot="+inhibited,
                         "-action", "watchdog=poweroff"])
        model = case in smc.CASES
        traced = model or tco or case in REJECTIONS or case in HELD or case in supervisor.HALTS
        if traced or case in FAULT_CASES:
            trace.enable(args, folder, tco or model)
        if model or case in supervisor.HALTS:
            flushed = int(case in smc.ACTIVE) if model else supervisor.HALTS[case][0]
            fallback = folder/"fallback"
            fallback.mkdir()
            boot = prepare(fallback, qemu, kernel, ovmf, "storage-recover-"+str(flushed))
            log, observed = supervisor.supervise(args, folder, case)
            events = (folder/"trace").read_text()
            if tco:
                events = trace.timer(log, events, False)
                print("PASS two TCO expirations, no guest refresh, chipset poweroff")
            if case in smc.REFUSAL:
                rows = events.splitlines()
                first = trace.fence()[0]
                supervisor.require(rows.count(first) == 1 and rows[rows.index(first):] == trace.fence(),
                                   "unexpected write or device activity after SMC refusal")
            else:
                if model:
                    supervisor.ordered(log, ["SMC job stable, countdown advanced before handoff",
                                             "adjacent root and IRTA", "storage phase 0"])
                trace.verify(log, events, "storage-halt-silent" if tco or model else case, observed)
            supervisor.disks(sata, usb, flushed)
            # Fresh CPU, RAM, firmware variables and boot disk. Keep the
            # original data drives without reseeding or repairing either.
            p = subprocess.run(boot+devices, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=50)
            log = p.stdout.decode(errors="replace").replace("\r", "")
            supervisor.require(p.returncode == 33 and "vtd-guest: storage phase" not in log,
                               "recovery guest failed or issued test writes: "+log[-900:])
            supervisor.ordered(log, ["cold remapper verified twice", "four-level translation",
                                     f"recovery verified both disks, flushed={flushed}, no guest writes", "result=pass"])
            supervisor.disks(sata, usb, flushed)
            print("PASS SrvrOS VT-d guest", case, "recovered both original disks")
            return
        try:
            p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=50)
        except subprocess.TimeoutExpired as exc:
            print((exc.stdout or b"")[-1500:].decode(errors="replace"))
            raise
        log = p.stdout.decode(errors="replace").replace("\r", "")
        if traced:
            events = (folder/"trace").read_text()
            if case == supervisor.INHIBITED:
                supervisor.require(p.returncode == 33, "failed inhibited watchdog check")
                trace.timer(log, events, True)
                supervisor.disks(sata, usb, 0)
                print("PASS SrvrOS VT-d guest", case, "refused before arming or DMA")
                return
            trace.verify(log, events, case)
            if case == "storage-exclusive":
                trace.challenge(log, events)
            supervisor.disks(sata, usb, 3 if case in HELD else 0)
        markers = ["cold remapper verified twice"]
        refusal = {"storage-refused": "absent release refused",
                   "storage-interrupted": "interrupted root change",
                   "storage-master": "master change invalidated release after restoration",
                   "storage-intx": "INTx change invalidated release after restoration",
                   "storage-msi": "MSI change invalidated release after restoration",
                   "storage-drift": "changed IRTA size refused"}
        refusal.update(REJECTIONS)
        blocked = case in refusal
        if blocked or case == "storage-released" or case in HELD:
            markers.append("adjacent root and IRTA")
            if case in REJECTIONS or case in HELD:
                markers.append("nine PCI functions reserved")
                if blocked and "vtd-guest: fresh global" in log:
                    raise RuntimeError("accepted uncertain register drain")
                if not blocked:
                    markers.append("fresh global read and write drain")
            if blocked:
                markers.append(refusal[case])
                if any("vtd-guest: "+msg in log for msg in ("four-level translation", "released predecessor",
                                                             "storage phase", "distinct DMA payloads")):
                    raise RuntimeError("continued after failed handoff")
            else:
                markers += ["released predecessor replaced once", "four-level translation", "storage phase 0",
                            "distinct DMA payloads"]
                if case in HELD:
                    markers.append("accepted write retired")
                markers += ["storage phase 1",
                            "uncertain invalidation" if case == "storage-tail-lost" else "selective invalidation confirmed",
                            "peer DMA spanned retirement", "storage phase 2"]
                if case in HELD:
                    markers.append("retired source still fenced")
                markers.append("inherited pages unchanged")
        elif case in ("cutoff-pci", *FAULT_CASES):
            if case in FAULT_CASES:
                events = (folder/"trace").read_text()
                trace.fault_page(log, events, case == "cutoff-read")
                trace.challenge_fault(log, events, case == "cutoff-read")
            markers += ["four-level translation",
                        "independent PCI cutoff blocked active write, queue untouched" if case == "cutoff-pci"
                        else "independent VT-d cutoff faulted active read, master still on" if case == "cutoff-read"
                        else "independent VT-d cutoff faulted active write, master still on",
                        "protected payload unchanged, both pages pinned, peer DMA and MSI verified"]
        elif case == "missing-receipt":
            markers += ["four-level translation", "idle source missing receipt, fenced and pinned, peer DMA and MSI live"]
            if "selective invalidation confirmed" in log or "no pending tickets" in log:
                raise RuntimeError("retired a mapping with an outstanding request")
        elif case in ("loaded", "inactive-queue"):
            markers.append("loaded root and IRTA refused" if case == "loaded" else "inactive IQA refused")
            if "vtd-guest: four-level translation" in log:
                raise RuntimeError("replaced unowned tables")
        elif case == "storage-extra":
            markers += ["four-level translation", "additional SATA disk refused"]
        elif case != "inventory":
            markers += ["four-level translation", "distinct DMA payloads"]
        if case in ("retire", "lost-ack", "hidden", "storage", "storage-lost"):
            markers += ["selective invalidation confirmed" if case in ("retire", "storage") else "uncertain invalidation",
                        "peer DMA spanned retirement"]
        if case in ("storage", "storage-lost"):
            markers.insert(2, "storage phase 0")
            markers.insert(4, "storage phase 1")
            markers.append("storage phase 2")
        if "distinct DMA payloads" in markers and case != "domains":
            markers.insert(markers.index("distinct DMA payloads")+1,
                           "DMA admission sealed, late request refused, no pending tickets")
        markers.append("result=pass")
        indices = [log.find("vtd-guest: "+marker) for marker in markers]
        if (p.returncode != 33 or indices != sorted(indices) or "vtd-guest: refused" in log or
                any(log.count("vtd-guest: "+marker) != 1 for marker in markers)):
            print(log[-2800:])
            raise RuntimeError(f"guest exit {p.returncode}")
        if case == "storage-extra" or blocked:
            if not blocked and log.count("ahci: refusing unprovisioned link on port 1 before DMA") != 1:
                raise RuntimeError("refusal did not identify the second link")
            empty = bytearray(16*1024*1024)
            empty[2048:2560] = bytes((i*17+23)&255 for i in range(512))
            if any(path.read_bytes() != empty for path in ((sata,) if blocked else (sata, other))):
                raise RuntimeError("unexpected SATA write after refusal")
        elif case.startswith("storage"):
            with sata.open("rb") as stream:
                stream.seek(4096)
                for phase in range(3):
                    if stream.read(512) != bytes((i*73+phase+17)&255 for i in range(512)):
                        raise RuntimeError("SATA backing image mismatch")
        print("\n".join(row for row in log.splitlines() if "vtd-guest:" in row))
        print("PASS SrvrOS VT-d guest", case)


if __name__ == "__main__":
    for name in sys.argv[3:] or CASES:
        trial(sys.argv[1], sys.argv[2], name)
