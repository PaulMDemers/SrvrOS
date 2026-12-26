"""Q35 only. Compare two histories behind the Pro's post-loader GSTS value."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1])]
import air_loader_iommu_smoke as vm
from loader_boundary import LOADER, require


def status(q, expected_root, active):
    # Check both ends of the table fingerprint, independently of TE.
    expected = vm.DISABLED | (vm.ENABLE if active else 0)
    require(q.command("readl", vm.VTD + 0x1c) == expected, "Unexpected emulated status")
    require(q.command("readq", vm.VTD + 0x20) == expected_root, "Root changed")
    digest = vm.verify_root(q, expected_root)
    require(q.command("readl", vm.VTD + 0x1c) == expected, "Status drift")
    return dict(gsts=hex(expected), root=hex(expected_root), digest=hex(digest))


def exercise(q, root, active, keep, process, debug):
    edu = q.edu(vm.EDU_SLOT)
    data = root + vm.ARENA_PAGES * vm.PAGE + vm.SCRATCH_OFFSET
    digest = vm.verify_root(q, root)
    require(not q.command("readl", vm.VTD + 0x1c) & vm.ENABLE, "Unprepared VM")
    # Latch both table pointers, leaving interrupt remapping disabled.
    q.command("writeq", vm.VTD + 0x20, root)
    q.command("write", vm.INTERRUPT_ROOT, vm.PAGE, "0x" + "00" * vm.PAGE)
    q.command("writeq", vm.VTD + 0xb8, vm.INTERRUPT_ROOT | 7)
    q.command("writel", vm.VTD + 0x18, vm.DISABLED)
    status(q, root, False)
    if active:
        q.command("writel", vm.VTD + 0x18, vm.ENABLE)
    before = status(q, root, active)
    vm.check_dma(q, edu, data, active)
    vm.check_dma(q, edu, vm.AFTER_GRAPHICS, False)
    q.command("writeb", data + 8, 1)
    marker = f"srvr-iommu-kernel keep={int(keep)}\n"
    guest = vm.wait_for_output(debug, lambda s: marker in s or "kernel unsupported" in s, process, 60)
    require(marker in guest and "kernel unsupported" not in guest and
            "srvr-iommu-kernel table lifetime reservation verified\n" in guest and
            f"srvr-iommu-kernel prepared root={root:016x} digest={digest:016x}\n" in guest,
            "No matching kernel handoff")
    after = status(q, root, active and keep)
    vm.check_dma(q, edu, data, active and keep)
    vm.check_dma(q, edu, vm.AFTER_GRAPHICS, False)
    require(vm.verify_root(q, root) == digest, "Test tables changed")
    return dict(before=before, after=after, blocked_before=active, blocked_after=active and keep)


def boot(folder, active, keep, loader):
    folder.mkdir()
    disk = vm.fixture_disk(folder, Path("build/tests/air-loader-iommu"), loader,
                           Path("build/intel-air-peer-preflight/AIRPEER.EFI"),
                           "keep" if keep else "default")
    debug, trace, events = (folder / item for item in ("debug", "trace", "events"))
    events.write_text("vtd_reg_write_gcmd\nvtd_reg_dmar_root\n")
    with tempfile.TemporaryDirectory(prefix="pro121-") as temp, socket.socket(socket.AF_UNIX) as sock:
        channel = Path(temp) / "qtest"
        cmd = ["qemu-system-x86_64", "-machine", "q35", "-accel", "tcg", "-m", "2560M",
               "-drive", f"if=pflash,format=raw,readonly=on,file={vm.default_ovmf_path()}",
               "-display", "none", "-serial", f"file:{folder / 'serial'}", "-monitor", "none",
               "-nic", "none", "-no-reboot", "-device", "intel-iommu,intremap=on",
               "-device", f"edu,addr={vm.EDU_SLOT:#x},dma_mask=0xffffffff",
               "-drive", f"format=raw,file={disk}", "-debugcon", f"file:{debug}",
               "-qtest", f"unix:{channel},server=on,wait=off", "-qtest-log", "/dev/null",
               "-trace", f"events={events},file={trace}"]
        with (folder / "qemu.log").open("w") as out, subprocess.Popen(cmd, stdout=out, stderr=out) as proc:
            try:
                pattern = r"^srvr-iommu-efi root=([0-9a-f]+)\n"
                text = vm.wait_for_output(debug, lambda s: re.search(pattern, s, re.M), proc, 60)
                roots = re.findall(pattern, text, re.M)
                require(len(roots) == 1 and "srvr-iommu-efi native refused foreign hardware" in text
                        and "srvr-iommu-efi segment zero root bridge verified" in text, "Wrong fixture")
                root = int(roots[0], 16)
                require(root % vm.PAGE == 0 and 0x100000 <= root <=
                        0x10000000 - (vm.ARENA_PAGES + 1) * vm.PAGE, "Unexpected fixture root")
                vm.wait_for(lambda: vm.connect(sock, channel), "QTest unavailable")
                sock.settimeout(5)
                with sock.makefile("rwb", buffering=0) as stream:
                    result = exercise(vm.Qtest(stream), root, active, keep, proc, debug)
            finally:
                if proc.poll() is None:
                    proc.terminate()
                    try:
                        proc.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        proc.wait()
    events = trace.read_text()
    writes = [int(v, 16) for v in re.findall(r"vtd_reg_write_gcmd status 0x[0-9a-f]+ value 0x([0-9a-f]+)", events)]
    expected = [vm.DISABLED] + ([vm.ENABLE] if active else []) + ([0] if active and not keep else [])
    require(writes == expected and events.count("vtd_reg_dmar_root") == 1, "Unexpected VT-d trace")
    # Keep the trace, test payload and serial evidence without the disposable ESP.
    disk.unlink()
    result["commands"] = [hex(v) for v in writes]
    return result


def main():
    if not __debug__:
        sys.exit("Fixture requires Python assertions")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for disposable Q35 records")
    output = parser.parse_args().output
    loader = Path("build/limine-binary/BOOTX64.EFI")
    require(hashlib.sha256(loader.read_bytes()).hexdigest() == LOADER, "Wrong Limine release")
    output.mkdir()
    records = {}
    for mode, active, keep in (("off", False, False), ("on", True, False), ("keep", True, True)):
        records[mode] = boot(output / mode, active, keep, loader)
        print(mode, records[mode], flush=True)
    require(records["off"]["after"] == records["on"]["after"], "Different post-loader observations")
    require(records["on"]["before"] == records["keep"]["before"], "Different initial tables")
    (output / "result.json").write_text(json.dumps(dict(q35=records, native_grants=0), indent=2) + "\n")


if __name__ == "__main__":
    main()
