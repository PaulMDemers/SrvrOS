"""Boot a separate SrvrOS diagnostic in a disposable, single-CPU Q35."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


CASES = ("inventory", "domains", "retire", "lost-ack", "hidden")


def trial(qemu, kernel, case):
    if case not in CASES:
        raise ValueError(case)
    ovmf = Path(os.getenv("OVMF_DIR", "/usr/share/OVMF"))
    with tempfile.TemporaryDirectory(prefix="vtd-kernel-") as temporary:
        folder = Path(temporary)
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
        args = [qemu, "-machine", "q35,accel=tcg", "-cpu", "max", "-smp", "1", "-m", "512M",
                "-nodefaults", "-no-reboot", "-display", "none", "-nic", "none", "-serial", "stdio",
                "-device", "VGA,addr=1", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
                "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf}/OVMF_CODE_4M.fd",
                "-drive", f"if=pflash,format=raw,file={folder}/vars",
                "-drive", f"if=none,id=boot,file={disk},format=raw,snapshot=on",
                "-device", "virtio-blk-pci,drive=boot,addr=5",
                "-device", "intel-iommu,intremap=on,aw-bits=48",
                "-device", "edu,addr=6,dma_mask=0xffffffff", "-device", "edu,addr=7,dma_mask=0xffffffff"]
        try:
            p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=50)
        except subprocess.TimeoutExpired as exc:
            print((exc.stdout or b"")[-1500:].decode(errors="replace"))
            raise
        log = p.stdout.decode(errors="replace").replace("\r", "")
        markers = ["cold remapper verified twice"]
        if case != "inventory":
            markers += ["four-level translation", "distinct DMA payloads"]
        if case in ("retire", "lost-ack", "hidden"):
            markers += ["selective invalidation confirmed" if case == "retire" else "uncertain invalidation",
                        "peer DMA spanned retirement"]
        markers.append("result=pass")
        indices = [log.find("vtd-guest: "+marker) for marker in markers]
        if (p.returncode != 33 or indices != sorted(indices) or "vtd-guest: refused" in log or
                any(log.count("vtd-guest: "+marker) != 1 for marker in markers)):
            print(log[-2800:])
            raise RuntimeError(f"guest exit {p.returncode}")
        print("\n".join(row for row in log.splitlines() if "vtd-guest:" in row))
        print("PASS SrvrOS VT-d guest", case)


if __name__ == "__main__":
    for name in sys.argv[3:] or CASES:
        trial(sys.argv[1], sys.argv[2], name)
