"""Q35 only. Observe a paused virtual CPU after EFI exit without patching Limine."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import LOADER, OFF, PRO, exercise, fields, require, run_guest, vm

BINS = Path("build/tests/pro121-exit")
LOADER_FILE = Path("build/limine-binary/BOOTX64.EFI")
# Only QTest models fixture-side changes at the marker. The observer reads.
IR = vm.INTERRUPT_REMAP
CASES = {
    "retry": (PRO, (), False),
    "transient": (PRO, (IR, 0, PRO ^ OFF), False),
    "loader": (PRO, (), False),
    "firmware": (PRO, (IR, 0), False),
    "split": (PRO, (IR,), False),
    "inactive": (OFF, (), False),
    "keep": (PRO, (), True),
}
OFFSETS = (28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28)


def decode(words, identity, root):
    require(len(words) == 30 and words[:15] == words[15:], "Unstable exit samples")
    require(all(type(v) is int and 0 <= v < 0xffffffff for v in words), "Invalid dword")
    values = dict(zip(OFFSETS, words))
    require([values[i] for i in OFFSETS] * 2 == words, "Torn exit sample")
    def pair(offset):
        return values[offset] | values[offset + 4] << 32
    require((values[0], pair(8), pair(16)) == tuple(identity) and values[16] & 8,
            "Different remapper")
    require(pair(32) == root and pair(184) == vm.INTERRUPT_ROOT | 7, "Table pointer drift")
    require(values[28] in (PRO, OFF | IR, OFF), "Unknown exit state")
    return values[28]


def observe(read32, identity, root):
    # Only these fixed offsets. RTADDR and IRTA are values, never addresses to access.
    words = [read32(i) for i in OFFSETS * 2]
    return decode(words, identity, root), words


def addresses(debug):
    matches = re.findall(r"^q35-marker loader=([a-f0-9]+) notify=([a-f0-9]+) exit=([a-f0-9]+)$",
                         debug.read_text(), re.M)
    require(len(matches) == 1, "Missing or repeated marker")
    base, callback, service = (int(i, 16) for i in matches[0])
    require(base % 4096 == 0 and all(0x100000 <= n < 0xa0000000 for n in
            (base, base + 0x4e000, callback, service)), "Invalid Q35 code address")
    return base, callback, service


def wait(tmp, proc, name):
    deadline = time.monotonic() + 40
    while not (tmp / name).exists():
        require(proc.poll() is None and time.monotonic() < deadline, "Stopped before " + name)
        time.sleep(.02)


def capture(tmp, folder, q, root, token, identity, gate, changes, *, layout=None, inject=None):
    page = root + vm.ARENA_PAGES * vm.PAGE
    debug = folder / "debug"
    (tmp / "addresses").write_text(json.dumps(addresses(debug)))
    if folder.name == "retry":
        (tmp / "retry").touch()
    if layout:
        (tmp / "layout").write_text(json.dumps(layout))
    script = Path(__file__).with_name("exit_guest.py").resolve()
    cmd = ["gdb", "-nx", "-batch", "-iex", "set auto-load off", "-iex", "set debuginfod enabled off",
           "-ex", "set architecture i386:x86-64", "-x", str(script)]
    with (folder / "exit.log").open("w") as log, subprocess.Popen(
            cmd, cwd=tmp, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL) as proc:
        try:
            wait(tmp, proc, "armed")
            q.command("writeb", gate, 1)
            (tmp / "armed.resume").touch()
            wait(tmp, proc, "notify")
            require(q.command("readq", page + 2144) == 0, "Early notification")
            # Simulate a provider in the disposable guest, separately from the probe.
            for value in changes:
                q.command("writel", vm.VTD + 24, value)
            (tmp / "notify.resume").touch()
            wait(tmp, proc, "sample")
            require(q.command("readq", page + 2144) == 1 and q.command("readq", page + 144) == token
                    and "pro121-kernel" not in debug.read_text(), "Wrong exit or boot")
            status, words = observe(lambda offset: q.command("readl", vm.VTD + offset), identity, root)
            require(proc.poll() is None and q.command("readq", page + 2144) == 1, "Lost stop")
            restore = inject(q, page) if inject else None
            (tmp / "sample.resume").touch()
            if restore:
                wait(tmp, proc, "restore")
                restore()
                (tmp / "restore.resume").touch()
            require(proc.wait(timeout=10) == 0, "Debugger failure")
        finally:
            if proc.poll() is None:
                proc.kill()
    return dict(exit=fields(status), words=words, identity=identity, root=root, token=f"{token:016x}")


def run_case(folder, initial, changes, keep):
    folder.mkdir()
    token = secrets.randbits(63) + 1
    commands = [OFF] + ([initial ^ OFF] if initial != OFF else []) + list(changes)
    middle = OFF | changes[-1] if changes else initial
    if not keep and middle != OFF:
        commands += ([IR] if middle == PRO else []) + [0]
    def guest(q, root, proc, debug, tmp):
        sample = {}
        def boundary(*args):
            sample.update(capture(tmp, folder, *args, changes))
        result = exercise(q, root, proc, debug, "exit", initial, keep, token, boundary=boundary)
        require(sample["exit"] == fields(middle), "Wrong exit sample")
        return dict(result, **sample)
    return run_guest(folder, BINS, keep, LOADER_FILE, True, commands, guest,
                     trace_writes=True, exit_probe=True)


def main():
    require(__debug__, "Assertions required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    output = parser.parse_args().output
    require(hashlib.sha256(LOADER_FILE.read_bytes()).hexdigest() == LOADER, "Unexpected loader")
    output.mkdir()
    records = {}
    for name, spec in CASES.items():
        r = run_case(output / name, *spec)
        records[name] = r
        print(name, *(r[k]["gsts"] for k in ("efi", "exit", "kernel")), flush=True)
    (output / "result.json").write_text(json.dumps(dict(loader=LOADER, q35=records,
        native_grants=0, physical_writer="unknown", dma_completion=False), indent=2) + "\n")


if __name__ == "__main__":
    main()
