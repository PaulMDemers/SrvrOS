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
LATE = ("snp_late", "snp_collected")
ACK = ROOT + 2*PAGE + 8*8


def checkpoints(step):
    return "".join(f"snp checkpoint={i}\n" for i in range(1, step+1))


def message(name):
    if name in LATE:
        return checkpoints(2) + f"snp late=1 collected={int(name == 'snp_collected')} pinned=3\n"
    known, calls, result = CASES[name]
    return f"snp handles=3 instances=1 sent=2 known={known} caller_polls={calls} result={result} pinned=3 disconnect=0\n"


def capture(data, count=2):
    """QEMU filter-dump on x86. Require the exact frames due at this point."""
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
    if count not in (1, 2) or tuple(packets) != FRAMES[:count]:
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


def late_arena(name, step):
    """Steps 1 and 2 await acknowledgement. Step 3 is after release."""
    if name not in LATE or step not in (1, 2, 3):
        raise ValueError("unexpected SNP checkpoint")
    data = bytearray(3 * PAGE)
    data[:64] = FRAMES[0]
    if step > 1:
        data[PAGE:PAGE+64] = FRAMES[1]
    second = ROOT + PAGE if step > 1 else 0
    returned = second if name == "snp_collected" else 0
    struct.pack_into("<9Q", data, 2*PAGE, ROOT, second, ROOT, 0, returned, 0,
                     min(step, 2), 4 if returned else 2, step-1)
    return data


def memory(pci, address, size):
    if address < 0x100000 or address + size > 0x20000000:
        raise RuntimeError("outside guest RAM")
    return pci.command("read", address, size).to_bytes(size, "big")


def observe(name, pci, step=None):
    if name not in LATE and step is not None:
        raise ValueError("unexpected SNP checkpoint")
    expected = late_arena(name, step) if name in LATE else arena(name)
    if b"".join(memory(pci, ROOT+i*PAGE, PAGE) for i in range(3)) != expected:
        raise RuntimeError("changed SNP caller buffers or return records")
    if step == 3:
        # Firmware may have freed the ring. Only the caller pages survive.
        return
    bar = BARS[0]
    ring = pci.command("readq", bar + 0x3800)
    head = pci.command("readl", bar + 0x3810)
    if (ring % 128 or (ring < ROOT + 3*PAGE and ROOT < ring + 256) or
            head >= 16 or pci.command("readl", bar + 0x3818) != head or
            pci.command("readl", bar + 0x3808) != 256 or pci.command("readl", bar + 0x400) != 0x400fa):
        raise RuntimeError("unexpected firmware transmit ring")
    descriptors = memory(pci, ring, 256)
    # The ring starts at an arbitrary index. Inspect only live descriptors.
    spans = [(ROOT, ROOT + 3*PAGE), (ring, ring + 256)]
    # With a return between sends, this OVMF build reuses its private
    # packet copy. Check each frame while it is current. The simultaneous
    # submissions still require two disjoint, intact copies.
    frames = FRAMES if step is None else (FRAMES[step-1],)
    for i, frame in enumerate(frames):
        address, status = struct.unpack_from("<QQ", descriptors, 16*((head-len(frames)+i) % 16))
        if (status != 0x10b000040 or any(lo < address + 64 and address < hi for lo, hi in spans)
                or memory(pci, address, 64) != frame):
            raise RuntimeError("unexpected firmware descriptor or copied frame")
        spans.append((address, address + 64))
    return ring, head, descriptors


def acknowledge(name, pci, previous):
    step = 1 if previous is None else 2
    current = observe(name, pci, step)
    if previous is not None:
        ring, head, descriptors = previous
        pos = 16 * head
        # Only the next descriptor may change, including at wraparound.
        # Both descriptors now point to the second packet's bytes.
        first = 16 * ((head-1) % 16)
        if (current[:2] != (ring, (head+1) % 16) or current[2][:pos] != descriptors[:pos] or
                current[2][pos+16:] != descriptors[pos+16:] or
                current[2][pos:pos+16] != descriptors[first:first+16]):
            raise RuntimeError("unexpected ring change after empty SNP poll")
    pci.command("writeq", ACK, step)
    return current
