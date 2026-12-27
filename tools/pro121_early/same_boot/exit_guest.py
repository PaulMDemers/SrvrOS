"""Loaded by GDB inside an isolated Q35 test. Only virtual CPU breakpoints."""
import json
from pathlib import Path
import time

import gdb


def check(condition, detail):
    if not condition:
        raise gdb.GdbError(detail)


def reg(name):
    return int(gdb.parse_and_eval("$" + name)) & ((1 << 64) - 1)


def stop_at(address):
    bp = gdb.Breakpoint(f"*{address:#x}", type=gdb.BP_HARDWARE_BREAKPOINT, temporary=True)
    gdb.execute("continue")
    check(reg("rip") == address and not bp.is_valid(), "Unexpected virtual CPU stop")


def barrier(name):
    Path(name).touch(exist_ok=False)
    until = time.monotonic() + 25
    while not Path(name + ".resume").exists():
        check(time.monotonic() < until, "QTest handshake expired")
        time.sleep(0.02)


def probe():
    base, callback, service = json.loads(Path("addresses").read_text())
    gdb.execute("target remote ./gdb")
    # First call and success merge in the pinned x86-64 image.
    # The event itself is not proof of success.
    barrier("armed")
    layout = json.loads(Path("layout").read_text()) if Path("layout").exists() else None
    call, success = (layout["call"], layout["success"]) if layout else (0xec82, 0xecf8)
    stop_at(base + call)
    memory = gdb.selected_inferior().read_memory
    if layout:
        pattern = bytes.fromhex(layout["site"])
        check(bytes(memory(reg("rip"), len(pattern))) == pattern, "Source loader mismatch")
    else:
        check(bytes(memory(reg("rip"), 11)) == bytes.fromhex("ff90e80000004885c0746b"),
              "First exit site changed")
        check(bytes(memory(base + 0xeced, 12)) == bytes.fromhex("ff90e80000004885c075b8fa"),
              "Retry or success site changed")
    check(int.from_bytes(memory(reg("rax") + 0xe8, 8), "little") == service, "Wrong EFI service")
    print("exit-call efi=verified", flush=True)
    if Path("retry").exists():
        # Disposable Q35 negative control only. Reject the first attempt
        # with a stale map key. Do not touch loader memory or EFI tables.
        gdb.execute("set $rdx = $rdx ^ 1")
        stop_at(base + call + 6)
        check(reg("rax") == 0x8000000000000002, "First exit was not rejected")
        stop_at(base + (call if layout else 0xeced))
        check(int.from_bytes(memory(reg("rax") + 0xe8, 8), "little") == service, "Wrong retry")
        print("exit-retry rejected=invalid-parameter", flush=True)
    stop_at(callback)
    print("exit-notify", flush=True)
    barrier("notify")
    stop_at(base + success)
    check(reg("rax") == 0 and bytes(memory(reg("rip"), 1)) == b"\xfa", "EFI exit failed")
    print(f"exit-success rva={success:x} status=0", flush=True)
    original = reg("cr3") if layout else None
    barrier("sample")
    if layout:
        print(f"before cr0={reg('cr0'):x} cr3={original:x} cr4={reg('cr4'):x}", flush=True)
        stop_at(base + layout["probe"])
        check(reg("eflags") & 512 == 0 and reg("cr3") == original, "Unexpected entry")
        if layout["mapped"]:
            stop_at(base + layout["sampler"])
            check(reg("cr3") == 0x8b800000 and reg("cr0") & 0x10000, "Wrong CPU protection")
            for slot, expected in ((0x8b800010, 0x8b801001), (0x8b801000, 0x8b802001),
                                   (0x8b802000, 0x8b803001), (0x8b803000, 0xfed90019)):
                check(int.from_bytes(memory(slot, 8), "little") & ~32 == expected, "Alias changed")
            print("alias verified supervisor RO PAT=3", flush=True)
        stop_at(base + layout["returned"])
        check(reg("cr3") == original and reg("eflags") & 512 == 0, "Root not restored")
        check(bytes(memory(original + 16, 8)) == bytes(8), "Original slot changed")
        print("probe returned root=restored", flush=True)
        if layout["restore"]:
            barrier("restore")
    gdb.execute("detach")


probe()
