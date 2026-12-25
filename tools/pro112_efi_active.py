"""Independent Q35 observations for the active EFI handoff. No assigned devices."""
import re
import struct

from test_intel_peer_dma_q35 import VTD, PAGE
from vtd_q35_trace import reg

ROOT = 0x10000000
RING = 0x8000001000
ARENA = "arena=10000000\n"
QUEUED = ARENA + "queued target=1 peer=1\n"
RETIRED = QUEUED + "retired target=2 drains=3\n"
EVENTS = ("vtd_reg_write", "vtd_dmar_enable", "vtd_dmar_translate", "vtd_dmar_fault",
          "ioapic_mem_write", "ioapic_set_irq", "pic_ioport_write")
COUNTS = {"write_blocked": (0, 0), "half_drain": (2, 1), "gap_halt": (2, 3), "contained": (2, 4)}

CASES = tuple(COUNTS)
BARS = (0x800a0000, 0x80080000)


def image(name):
    """Reconstruct every page, including unused slots and incomplete descriptors."""
    result = bytearray(14 * PAGE)

    def put(offset, *words):
        struct.pack_into("<" + "Q"*len(words), result, offset, *words)

    put(0, ROOT + PAGE + 1)
    put(PAGE + 16*0xfa, 9, 0x302)
    for n, count in enumerate(COUNTS[name]):
        top = (2 + n*4)*PAGE
        withdrawn = not n and name != "write_blocked"
        put(PAGE + 16*(0x28 + n*8), 0 if withdrawn else ROOT+top+1, (n+1)*256+2)
        for i in range(3):
            put(top + i*PAGE + (8 if i == 0 else 0), ROOT+top+(i+1)*PAGE+3)
        perm = 1 if not n and name == "write_blocked" else 3
        put(top + 3*PAGE + 8, ROOT+(10+n)*PAGE+perm, ROOT+(12+n)*PAGE+1)
        put((12+n)*PAGE, 0x0102030405060708+n)
        incomplete = not n and name != "half_drain"
        for index in range(count + int(incomplete)):
            put((10+n)*PAGE + 16*index, RING+PAGE, 0x0b000040 | int(index < count) << 32)
    return result


def observe(name, pci, info):
    blocked = name in ("gap_halt", "contained")
    completion = {"write_blocked": 0, "half_drain": 0x12010000}.get(name, 0x12030000)
    registers = {0x20: ROOT, 0x28: 0x2800000000000000 if completion else 0, 0xf8: completion << 32,
                 0x220: RING if blocked else 0, 0x228: 0xc000000200000028 if blocked else 0}
    for offset, value in registers.items():
        if pci.command("readq", VTD+offset) != value:
            raise RuntimeError(f"{name} changed VT-d register {offset:#x}")
    if pci.command("readl", VTD+0x1c) != 0xc0000000 or pci.command("readl", VTD+0x34) != 2*blocked:
        raise RuntimeError("lost translation or unexpected fault")
    data = b"".join(pci.command("read", ROOT+i*PAGE, PAGE).to_bytes(PAGE, "big") for i in range(14))
    expected = image(name)
    if data != expected:
        raise RuntimeError(f"{name} changed table, descriptor or payload at "
                           f"{next(i for i, (a, b) in enumerate(zip(data, expected)) if a != b):#x}")
    pending = name in ("write_blocked", "gap_halt")
    # A consumed descriptor can still lack DD. Check both indices independently
    # of the memory image. Never read the clear-on-read interrupt cause here.
    for n, completed in enumerate(COUNTS[name]):
        head = completed + int(n == 0 and name != "half_drain")
        registers = {0xd0: 3 if n or pending else 0, 0x100: 0, 0x400: 0xa if not n and pending else 0,
                     0x3800: RING & 0xffffffff, 0x3804: RING >> 32, 0x3808: 128, 0x3810: head, 0x3818: head}
        for offset, value in registers.items():
            if pci.command("readl", BARS[n] + offset) != value:
                raise RuntimeError(f"{name} unexpected e1000 {n} register {offset:#x}")
    check_interrupts(name, pending, info("pic"), info("lapic"))


def check_interrupts(name, pending, pic, lapic):
    bits = "04" if pending else "00"
    if (not re.search(rf"^pic1: irr={bits} imr=ff isr=00 .* elcr=0c\b", pic, re.M) or
            not re.search(r"pic0: irr=.. imr=ff isr=00", pic)):
        raise RuntimeError(f"{name} unexpected legacy pending or mask state {pic[-260:]}")
    for pin in (10, 11, 21, 22):
        if not re.search(rf"pin {pin} +0x0000000000010000 .*masked", pic):
            raise RuntimeError(f"lost IOAPIC mask on {pin}")
    if not re.search(r"^ISR\s+\(none\)\s*$", lapic, re.M) or not re.search(
            r"^IRR[ \t]+(?:\(none\)|32)\s*$", lapic, re.M):
        raise RuntimeError(f"unexpected local vector {lapic[-200:]}")


def irq(n, pending=False):
    return [f"ioapic_set_irq vector: {pin} level: {level}" for level in ([1] if pending else [1, 0])
            for pin in (21+n, 10+n)]


def transfer(n, pending=False):
    return [f"vtd_dmar_translate dev 00:0{5+n}.00 iova {RING+slot*PAGE:#x} -> "
            f"gpa {ROOT+(10+2*slot+n)*PAGE:#x} mask 0xfff" for slot in (0, 1, 0)] + irq(n, pending)


def before_release(name):
    rows = [reg(0x20, ROOT), reg(0x18, 0x40000000), reg(0x18, 0x80000000), "vtd_dmar_enable enable 1"]
    rows += transfer(0, name == "write_blocked")
    if name != "write_blocked":
        rows += transfer(1) + transfer(0)
        rows += [reg(0x2c, 0xa0000000), reg(0xfc, 0x90010000 if name == "half_drain" else 0x90030000)]
    if name in ("contained", "gap_halt"):
        rows += transfer(1)
    return rows


def challenge(name):
    # Four denied reads of the third descriptor, then TXQE without DD.
    return [f"vtd_dmar_fault sid 0x28 fault 2 addr {RING+i:#x} write 0" for i in range(32, 48, 4)] + irq(
        0, name == "gap_halt")


def reroute():
    # Q35 recalculates the four PCI interrupt routes when INTx is disabled.
    return [f"ioapic_set_irq vector: {pin} level: 0" for pin in (21, 10, 22, 11, 23, 11, 20, 10)]


def relevant(lines):
    if sum(row.startswith("vtd_reg_write addr 0x20 ") for row in lines) != 1:
        raise RuntimeError("missing or duplicate root publication")
    for row in lines:
        # Allow timer and PS/2 activity, IOAPIC register selection and PIC
        # IRR/ISR selection. Preserve every routing, mask and PCI write.
        if re.fullmatch(r"ioapic_set_irq vector: (0|1|8|12) level: [01]", row):
            continue
        if re.fullmatch(r"ioapic_mem_write ioapic mem write addr 0x0 regsel: 0x[0-9a-f]+ size 0x4 val 0x[23][02468ace]", row):
            continue
        if re.fullmatch(r"pic_ioport_write master 0 addr 0x0 val 0x[ab]", row):
            continue
        yield row
