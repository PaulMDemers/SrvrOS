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
    stop_at(base + 0xec82)
    memory = gdb.selected_inferior().read_memory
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
        stop_at(base + 0xec88)
        check(reg("rax") == 0x8000000000000002, "First exit was not rejected")
        stop_at(base + 0xeced)
        check(int.from_bytes(memory(reg("rax") + 0xe8, 8), "little") == service, "Wrong retry")
        print("exit-retry rejected=invalid-parameter", flush=True)
    stop_at(callback)
    print("exit-notify", flush=True)
    barrier("notify")
    stop_at(base + 0xecf8)
    check(reg("rax") == 0 and bytes(memory(reg("rip"), 1)) == b"\xfa", "EFI exit failed")
    print("exit-success rva=ecf8 status=0", flush=True)
    barrier("sample")
    gdb.execute("detach")


probe()
