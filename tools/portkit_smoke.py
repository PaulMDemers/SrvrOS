"""Check native tools, modules, interactive debugging and workspace persistence over two UEFI boots."""
import argparse
import mmap
import shutil
from pathlib import Path
import tempfile

from devkit.stage import ROOT, command as generate, initialize_metadata
from devkit_smoke import check_program
from exfat_test_image import ExfatFixture, check_clean_image
from git_selfhost_smoke import sync_disks
from install_devkit_https import read_disk
from selfhost_smoke import UEFI_LOADER, command, ovmf_args, run_guest


def check_debugger(wait, serial):
    """Drive the compiler-built demo through its actual console."""
    serial.sendall(b"run /devkit/sdk/demo\n")
    wait(b"main at ", 30)
    for cmd, result in (
            (b"locals", b'label = "answer"'),
            (b"list", b"DBG_ENTER("),
            (b"break multiply if n == 2", b"Breakpoint 1 at multiply"),
            (b"continue", b"Hit breakpoint 1"),
            (b"print n", b"n = 2"),
            (b"bt", b"#1 main at "),
            (b"step", b"multiply at "),
            (b"print product", b"product = 14"),
            (b"finish", b"main at "),
            (b"locals", b"total = 21"),
            (b"next", b"main at "),
            (b"print total", b"total = 42")):
        wait(b"(srvrdbg) ", 30)
        serial.sendall(cmd + b"\n")
        wait(result, 30)
    wait(b"(srvrdbg) ", 30)
    serial.sendall(b"continue\n")
    wait(b"answer = 42", 30)
    wait(b"exited status=0", 30)
    wait(b"srv> ", 30)


def exercise(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True)
    disk = base / "work.exfat"
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "probe"
        shutil.copytree(ROOT / "tools/portkit/probe", src)
        for name in ("srvrdbg.h", "srvrdbg.c", "demo.c"):
            shutil.copyfile(ROOT / "tools/srvrdbg" / name, src / name)
        for name in ("test_dlfcn_module.c", "test_dlfcn_guest.c", "test_dlfcn_client.c"):
            shutil.copyfile(ROOT / "tools" / name, src / name)
        if args.gnu:
            # Take only the guest-built tools. The driver and loader must
            # be built from the current sources with the boot image's cc.
            shutil.copyfile(ROOT / "ports/srvros/gcc/driver.c", src / "driver.c")
            with read_disk(args.gnu) as sdk:
                for name in ("gcc/cc1", "bin/gas", "bin/gld"):
                    (src / name).parent.mkdir(exist_ok=True)
                    (src / name).write_bytes(sdk.read("sdk/" + name))
        generate(ROOT / "tools/mk_exfat_image.py", disk, "--work-disk", "--sdk=" + str(src))
    with disk.open("r+b") as stream, mmap.mmap(stream.fileno(), 0) as data:
        fs = ExfatFixture(data[:512])
        fs.data = data
        fs.add_directory_files("bulk", {f"f{i:05d}": b"" for i in range(12000)})
    initialize_metadata(disk)
    devices = ["-accel", "kvm"] if args.kvm else []
    devices += [*ovmf_args(), "-drive", f"if=none,id=probes,file={disk},format=raw",
                "-device", "virtio-blk-pci,drive=probes,disable-legacy=on", "-nic", "none"]

    def test(qmp, wait, serial, evidence, output):
        if UEFI_LOADER not in output:
            raise RuntimeError("expected source-built UEFI loader")
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 180)
        if evidence.name == "create":
            ok = check_program(serial, wait, output, "/fat/bin/sh /devkit/sdk/test.sh",
                               [b"PORTKIT_STORAGE_OK", b"ANSWER=41", b"ANSWER=42", b"DLFCN_SMOKE_OK",
                                b"DLFCN_IMPORTS_OK", b"LONG_ARGV_OK"])
        else:
            ok = (check_program(serial, wait, output, "/devkit/sdk/output reopen", [b"PORTKIT_STORAGE_OK"])
                  and check_program(serial, wait, output, "/devkit/sdk/answer", [b"ANSWER=42"])
                  and check_program(serial, wait, output,
                                    "/devkit/sdk/dltest /devkit/sdk/add.so "
                                    "/devkit/sdk/client.so /devkit/sdk/plugin.so",
                                    [b"DLFCN_SMOKE_OK", b"DLFCN_IMPORTS_OK"]))
        if not ok:
            raise RuntimeError("guest probe failed on " + evidence.name)
        if args.gnu:
            if evidence.name == "create":
                program = "/fat/bin/sh /devkit/sdk/gnu-modules.sh"
            else:
                program = ("/devkit/sdk/gnu-test /devkit/sdk/gnu-add.so "
                           "/devkit/sdk/gnu-client.so /devkit/sdk/gnu-plugin.so")
            if not check_program(serial, wait, output, program, [b"DLFCN_IMPORTS_OK", b"DLFCN_SMOKE_OK"]):
                raise RuntimeError("GNU library test failed on " + evidence.name)
        check_debugger(wait, serial)
        sync_disks(serial, wait, ["/devkit"])

    for session in ("create", "reopen"):
        logs = base / session
        logs.mkdir()
        with tempfile.TemporaryDirectory() as tmp:
            run_guest(args.qemu, None, logs, Path(tmp), args.image.resolve(), test,
                      "1536M", usb_boot=True, extra_devices=devices)
        print(session, "passed", flush=True)
    print(check_clean_image(disk), flush=True)
    with read_disk(disk) as fs:
        if fs.read("sdk/output.dat") != bytes(24 * 1024 * 1024) + b"tail!":
            raise RuntimeError("unexpected output data")
        rule = fs.read("sdk/answer.d")
        if not rule.startswith(b"answer.o:") or b"answer.h" not in rule or b"stdio.h" in rule:
            raise RuntimeError("unexpected header dependency rule " + repr(rule))
    print("PORTKIT_PROBE_OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--gnu", type=Path, help="read cc1, gas and gld from a guest-built developer disk")
    exercise(parser.parse_args())
