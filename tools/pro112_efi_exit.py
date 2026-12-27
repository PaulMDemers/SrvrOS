"""Check the real OVMF TX ring across ExitBootServices in a Q35 guest."""
import struct

from pro112_efi_active import BARS, PAGE, RING, VTD
import pro112_efi_snp as snp
from vtd_q35_trace import reg

ROOT = snp.ROOT + 3*PAGE
INHERITED = ROOT + 4*PAGE
ACK = ROOT + 7*PAGE - 8
SEND = "firmware send=1\n"
MARKER = SEND + "exit cleared=2\n"
# OVMF's multicast listener report on this isolated NIC.
FRAMES = (*snp.FRAMES, bytes.fromhex(
    "3333ff01020352540001020386dd600000000020000100000000000000000000000000000000"
    "ff0200000000000000000001ff0102033a0005020000010083007c9b00000000ff0200000000000000000001ff010203"))
EVENTS = ("vtd_reg_write", "vtd_dmar_enable", "vtd_dmar_translate", "vtd_dmar_fault")
COUNTS = {"exit_inherited": 0, "exit_partial": 0, "exit_stall": 1, "exit_held": 2, "exit_returned": 2}


def message(name):
    prefix = snp.message(name) + MARKER
    if name == "exit_inherited":
        return prefix + "refused inherited tables\n"
    if not COUNTS[name]:
        return prefix + "refused incomplete drain\n"
    return prefix + "isolated peer=1\n" + ("blocked firmware descriptor peer=2\n" if COUNTS[name] == 2 else "")


def firmware_send(name, pci, previous):
    snp.observe(name, pci, 3)
    current = snp.live_ring(pci, FRAMES[2:])
    snp.next_slot(previous, current)
    if pci.command("readq", ACK) != 0:
        raise RuntimeError("premature firmware checkpoint acknowledgement")
    if name == "exit_inherited":
        # Model a predecessor while the guest still runs at callback TPL.
        # Both tables live inside the reserved, zeroed fixture arena.
        if any(pci.command("readl", VTD+offset) for offset in (0x1c, 0x20, 0x24, 0xb8, 0xbc)):
            raise RuntimeError("unexpected initial remapper state")
        pci.command("writel", VTD+0x20, INHERITED)
        pci.command("writel", VTD+0xb8, INHERITED+PAGE+7)
        pci.command("writel", VTD+0x18, 0x41000000)
        if pci.command("readl", VTD+0x1c) != 0x41000000:
            raise RuntimeError("failed to latch predecessor tables")
    pci.command("writeq", ACK, 1)
    return current


def image(count, *, checkpoint=False):
    data = bytearray(8*PAGE)
    struct.pack_into("<Q", data, ACK-ROOT, 1 if checkpoint else 2)
    if count:
        struct.pack_into("<Q", data, 0, ROOT+PAGE+1)
        struct.pack_into("<QQ", data, PAGE+16*0x30, ROOT+2*PAGE+1, 0x202)
        for i in range(2, 5):
            struct.pack_into("<Q", data, i*PAGE + (8 if i == 2 else 0), ROOT+(i+1)*PAGE+3)
        struct.pack_into("<QQ", data, 5*PAGE+8, ROOT+6*PAGE+3, ROOT+7*PAGE+1)
        for i in range(count):
            struct.pack_into("<QQ", data, 6*PAGE+16*i, RING+PAGE, 0x10b000040)
        struct.pack_into("<Q", data, 7*PAGE, 0x0102030405060709)
    return data


def observe(name, pci, previous, *, checkpoint=False):
    ring, head, _ = previous
    if snp.memory(pci, ring, 256) != bytes([0xaf])*256:
        raise RuntimeError("missing OVMF fill in retired firmware ring")
    count = 0 if checkpoint else COUNTS[name]
    blocked = count == 2
    for bar, base, length, index, mask in (
            (BARS[0], ring, 256, head, 0) if blocked else (BARS[0], 0, 0, 0, 0),
            (BARS[1], RING, 128, count, 3) if count else (BARS[1], 0, 0, 0, 0)):
        for offset, value in ((0xd0, mask), (0x100, 0), (0x400, 0), (0x3800, base & 0xffffffff),
                              (0x3804, base >> 32), (0x3808, length), (0x3810, index), (0x3818, index)):
            if pci.command("readl", bar + offset) != value:
                raise RuntimeError(f"unexpected exit NIC register {bar+offset:#x}")
    inherited = name == "exit_inherited"
    root = INHERITED if inherited else (ROOT if count else 0)
    status = 0x41000000 if inherited else (0xc0000000 if count else 0)
    drain = 0 if checkpoint or inherited else (0x12030000 if count else 0x12010000)
    fault = (ring + 16*((head-1) % 16)) & -PAGE
    for offset, value in ((0x20, root), (0x28, 0), (0xb8, INHERITED+PAGE+7 if inherited else 0),
                          (0xf8, drain << 32),
                          (0x220, fault if blocked else 0), (0x228, 0xc000000200000028 if blocked else 0)):
        if pci.command("readq", VTD+offset) != value:
            raise RuntimeError(f"unexpected exit VT-d register {offset:#x}")
    if (pci.command("readl", VTD+0x1c) != status or
            pci.command("readl", VTD+0x34) != 2*blocked):
        raise RuntimeError("unexpected exit VT-d status")
    arena = b"".join(snp.memory(pci, ROOT+i*PAGE, PAGE) for i in range(8))
    if arena != image(count, checkpoint=checkpoint):
        raise RuntimeError("changed exit DMA tables, peer descriptors or payload")
    if checkpoint:
        snp.observe(name, pci, 3)
        pci.command("writeq", ACK, 2)


def accesses(name, devices, previous):
    def change(device, before, after):
        return [f"pci_cfg_read {device} @0x4 -> {before:#x}", f"pci_cfg_write {device} @0x4 <- {after:#x}",
                f"pci_cfg_read {device} @0x4 -> {after:#x}"]

    target, peer, _ = devices
    rows = []
    if name == "exit_inherited":
        rows += [reg(0x20, INHERITED), reg(0xb8, INHERITED+PAGE+7), reg(0x18, 0x41000000)]
    for device in devices:
        rows += change(device, 7, 0x403)
    if name == "exit_inherited":
        return rows
    if not COUNTS[name]:
        return rows + [reg(0xfc, 0x90010000)]
    rows += [reg(0xfc, 0x90030000), reg(0x20, ROOT), reg(0x18, 0x40000000),
             reg(0x18, 0x80000000), "vtd_dmar_enable enable 1"]
    transfer = [f"vtd_dmar_translate dev 00:06.00 iova {RING+slot*PAGE:#x} -> "
                f"gpa {ROOT+(6+slot)*PAGE:#x} mask 0xfff" for slot in (0, 1, 0)]
    rows += change(peer, 0x403, 0x407) + transfer
    if COUNTS[name] == 2:
        ring, head, _ = previous
        address = ring + 16*((head-1) % 16)
        rows += change(target, 0x403, 0x407)
        rows += [f"vtd_dmar_fault sid 0x28 fault 2 addr {address+i:#x} write 0" for i in range(0, 16, 4)]
        rows += change(target, 0x407, 0x403) + transfer
    return rows
