"""Cold boot the same 64 KiB ROM for every PCI configuration. No disk or EFI."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

from test_intel_peer_dma_q35 import Qtest, connect, wait_for


def request(stream, action, **args):
    stream.write(json.dumps({"execute": action, "arguments": args}).encode() + b"\n")
    stream.flush()
    while True:
        response = json.loads(stream.readline())
        if "event" not in response:
            assert "return" in response, response
            return response["return"]


def check_frame(monitor, root):
    # Ask the display model for the pixels it actually scans, independently
    # of the driver's reads from the framebuffer.
    shot = root / "screen.ppm"
    request(monitor, "screendump", filename=str(shot))
    fmt, dims, scale, pixels = shot.read_bytes().split(b"\n", 3)
    assert (fmt, dims, scale) == (b"P6", b"640 480", b"255"), (fmt, dims, scale)
    row = bytes.fromhex("135698") * 320 + bytes.fromhex("d48125") * 320
    assert pixels == row * 240 + bytes(c ^ 255 for c in row) * 240, pixels[:12]


def boot(rom, expected, display=True, peer=False, preset=None, machine="q35"):
    with tempfile.TemporaryDirectory(prefix="sr-reset-") as tmp:
        root = Path(tmp)
        log = root / "debug"
        cmd = [os.environ.get("QEMU", "qemu-system-x86_64"), "-S", "-machine",
               machine+",accel=tcg,smm=off", "-m", "64M", "-smp", "1", "-nodefaults",
               "-display", "none", "-monitor", "none", "-nic", "none", "-no-reboot",
               "-debugcon", f"file:{log}", "-bios", str(rom), "-qtest-log", "/dev/null",
               "-qtest", f"unix:{root}/io,server=on,wait=off",
               "-qmp", f"unix:{root}/mon,server=on,wait=off"]
        if display:
            cmd += ["-device", "VGA,addr=02.0,romfile="]
        if peer:
            cmd += ["-device", "edu,addr=03.0"]
        with subprocess.Popen(cmd) as vm:
            try:
                with socket.socket(socket.AF_UNIX) as io, socket.socket(socket.AF_UNIX) as mon:
                    io.settimeout(5)
                    mon.settimeout(5)
                    wait_for(lambda: connect(io, root/"io"), "qtest did not start")
                    wait_for(lambda: connect(mon, root/"mon"), "QMP did not start")
                    with io.makefile("rwb") as channel, mon.makefile("rwb") as monitor:
                        assert "QMP" in json.loads(monitor.readline())
                        request(monitor, "qmp_capabilities")
                        q = Qtest(channel)

                        def read(fn, reg):
                            q.command("outl", 0xcf8, 0x80000000 | (fn << 8) | reg)
                            return q.command("inl", 0xcfc)

                        if preset:
                            fn, reg, value = preset
                            read(fn, reg)
                            q.command("outw" if reg == 4 else "outl", 0xcfc, value)
                            assert read(fn, reg) & value == value
                        def state():
                            return [read(fn, reg) for fn in (16, 24)
                                    for reg in (4, 16, 20, 24, 28, 32, 36, 48)]
                        initial = state()
                        request(monitor, "cont")
                        wait_for(lambda: vm.poll() is not None or len(log.read_bytes()) >= len(expected),
                                 f"reset did not complete {expected}")
                        assert vm.poll() is None and log.read_text() == expected, log.read_bytes()
                        request(monitor, "stop")
                        if expected == "RKAV":
                            initial[0] |= 2
                            initial[1] = 0xe0000008
                            initial[3] = 0xe1000000
                            check_frame(monitor, root)
                        assert state() == initial, (state(), initial)
            finally:
                vm.terminate()
                vm.wait(timeout=5)


def main():
    build = Path(sys.argv[1])
    rom = build / "owner.bin"
    assert rom.stat().st_size == 65536
    boot(rom, "RKAV")
    boot(rom, "H", machine="pc")
    boot(rom, "D", display=False)
    for value in (1, 2, 4, 7):
        boot(rom, "D", preset=(16, 4, value))
    for off in (16, 24):
        boot(rom, "D", preset=(16, off, 0xe2000000))
    boot(rom, "P", peer=True, preset=(24, 4, 4))
    boot(rom, "RI", peer=True)
    print("PASS direct reset, verified 640x480 scanout and 10 refusals with unchanged PCI state")


if __name__ == "__main__":
    main()
