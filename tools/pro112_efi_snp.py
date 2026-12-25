"""Check OVMF transmit evidence in a disposable Q35 guest on a private one-port hub."""
import struct

from pro112_efi_active import BARS, PAGE, ROOT

# Known submissions, GetStatus calls after transmission, reconciliation.
CASES = {
    "snp_unknown": (1, 3, "UnknownReturn"),
    "snp_missing": (2, 1, "MissingReturn"),
    "snp_split": (1, 2, "IncompleteHistory"),
    "snp_matched": (2, 3, "matched"),
}
FRAMES = tuple(bytes.fromhex("52540001020452540001020388b5") + bytes([seq]) + bytes(49) for seq in (1, 2))


def message(name):
    known, calls, result = CASES[name]
    return f"snp handles=3 instances=1 sent=2 known={known} caller_polls={calls} result={result} pinned=3 disconnect=0\n"


def capture(data):
    """QEMU filter-dump on x86. Require complete records and both frames in order."""
    if data[:24] != struct.pack("<IHHIIII", 0xa1b2c3d4, 2, 4, 0, 0, 65536, 1):
        raise RuntimeError("missing QEMU Ethernet capture")
    pos = 24
    packets = []
    while pos < len(data):
        if pos + 16 > len(data):
            raise RuntimeError("truncated packet header")
        size, original = struct.unpack_from("<II", data, pos + 8)
        pos += 16
        if size != original or size < 14 or pos + size > len(data):
            raise RuntimeError("invalid packet length")
        packets.append(data[pos:pos + size])
        pos += size
    if tuple(packets) != FRAMES:
        raise RuntimeError("missing, repeated or unexpected fixture frame")


def arena(name):
    known, calls, _ = CASES[name]
    data = bytearray(3 * PAGE)
    for i, frame in enumerate(FRAMES):
        data[i*PAGE:i*PAGE+64] = frame
    second = ROOT + PAGE
    struct.pack_into("<8Q", data, 2*PAGE, ROOT, second, known, ROOT, second if calls == 3 else 0,
                     0, calls, second if name == "snp_split" else 0)
    return data


def observe(name, pci):
    def memory(address, size):
        if address < 0x100000 or address + size > 0x20000000:
            raise RuntimeError("outside guest RAM")
        return pci.command("read", address, size).to_bytes(size, "big")

    if b"".join(memory(ROOT+i*PAGE, PAGE) for i in range(3)) != arena(name):
        raise RuntimeError("changed SNP caller buffers or return records")
    bar = BARS[0]
    ring = pci.command("readq", bar + 0x3800)
    head = pci.command("readl", bar + 0x3810)
    if (ring % 128 or (ring < ROOT + 3*PAGE and ROOT < ring + 256) or
            head >= 16 or pci.command("readl", bar + 0x3818) != head or
            pci.command("readl", bar + 0x3808) != 256 or pci.command("readl", bar + 0x400) != 0x400fa):
        raise RuntimeError("unexpected firmware transmit ring")
    descriptors = memory(ring, 256)
    # The ring starts at an arbitrary index. Inspect the last two completed
    # descriptors and the firmware's private copies while the guest is halted.
    spans = [(ROOT, ROOT + 3*PAGE), (ring, ring + 256)]
    for i, frame in enumerate(FRAMES):
        address, status = struct.unpack_from("<QQ", descriptors, 16*((head-2+i) % 16))
        if (status != 0x10b000040 or any(lo < address + 64 and address < hi for lo, hi in spans)
                or memory(address, 64) != frame):
            raise RuntimeError("unexpected firmware descriptor or copied frame")
        spans.append((address, address + 64))
    return ring, head, descriptors
