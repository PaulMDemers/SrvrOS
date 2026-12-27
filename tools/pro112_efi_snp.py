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
EXIT = ("exit_held", "exit_returned", "exit_partial", "exit_stall", "exit_inherited")
COLLECTED = ("snp_collected", "exit_returned")
LATE = ("snp_late", "snp_collected", *EXIT)
# Registered sends, address receipts (0 is empty), matched slots, local result.
GATED = {
    "snp_guarded": (2, (ROOT, ROOT + PAGE, 0), 3, "balanced"),
    "snp_stolen": (2, (ROOT + PAGE, 0), 2, "MissingReturn"),
    "snp_outside": (1, (ROOT, ROOT + PAGE), 1, "UnknownReturn"),
    "snp_hidden": (1, (ROOT, 0), 1, "balanced"),
}
CHECKPOINTS = (*LATE, *GATED)
ALL = (*CASES, *CHECKPOINTS)
ACK = ROOT + 2*PAGE + 8*8


def checkpoints(step):
    return "".join(f"snp checkpoint={i}\n" for i in range(1, step+1))


def message(name):
    if name in GATED:
        sends, _, seen, result = GATED[name]
        text = (checkpoints(2) + f"snp closed=1 denied=6 sent={sends} matched={seen.bit_count()} local={result} "
                f"quiet={int(sends == 2)} pinned=3\n")
        if result != "balanced":
            return text + f"refused {result}\n"
        if sends != 2:
            return text + "refused UnrecordedTraffic\n"
        return text
    if name in LATE:
        return checkpoints(2) + f"snp late=1 collected={int(name in COLLECTED)} pinned=3\n"
    known, calls, result = CASES[name]
    return f"snp handles=3 instances=1 sent=2 known={known} caller_polls={calls} result={result} pinned=3 disconnect=0\n"


def capture(data, count=2, *, frames=FRAMES):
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
    if not 1 <= count <= len(frames) or tuple(packets) != frames[:count]:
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
    returned = second if name in COLLECTED else 0
    struct.pack_into("<9Q", data, 2*PAGE, ROOT, second, ROOT, 0, returned, 0,
                     min(step, 2), 4 if returned else 2, step-1)
    return data


def gated_arena(name, step):
    if step not in (1, 2, 3):
        raise ValueError("unexpected SNP checkpoint")
    sends, receipts, seen, result = GATED[name]
    data = bytearray(3 * PAGE)
    data[:64], data[PAGE:PAGE+64] = FRAMES
    # A third valid frame challenges each alias before and after collection.
    data[128:143] = FRAMES[0][:14] + b"\x03"
    records = [0] * 13
    records[0] = ROOT
    records[1] = ROOT + PAGE if sends == 2 else 0
    records[8] = (0, 1, 2 if sends == 2 else 3)[step-1]
    records[9] = sends
    records[11] = 3 if step == 1 else 6
    if step >= 2:
        records[3:3+len(receipts)] = receipts
        records[7] = len(receipts)
        records[10] = seen
        records[12] = int(result == "balanced")
    struct.pack_into("<13Q", data, 2*PAGE, *records)
    return data


def due(name, step):
    if step == 1:
        return GATED[name][0] if name in GATED else 1
    return 2


def memory(pci, address, size):
    if address < 0x100000 or address + size > 0x20000000:
        raise RuntimeError("outside guest RAM")
    return pci.command("read", address, size).to_bytes(size, "big")


def observe(name, pci, step=None):
    if name not in CHECKPOINTS and step is not None:
        raise ValueError("unexpected SNP checkpoint")
    if name in GATED:
        expected = gated_arena(name, step)
    else:
        expected = late_arena(name, step) if name in LATE else arena(name)
    if b"".join(memory(pci, ROOT+i*PAGE, PAGE) for i in range(3)) != expected:
        raise RuntimeError("changed SNP caller buffers or return records")
    if step == 3 and name in (*LATE, "snp_guarded"):
        # Firmware may have freed the ring. Only the caller pages survive.
        return
    frames = (FRAMES[step-1],) if name in LATE else FRAMES[:due(name, step)]
    return live_ring(pci, frames)


def live_ring(pci, frames):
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
    for i, frame in enumerate(frames):
        address, status = struct.unpack_from("<QQ", descriptors, 16*((head-len(frames)+i) % 16))
        if (status != 0x10b000000 + len(frame) or any(lo < address + len(frame) and address < hi for lo, hi in spans)
                or memory(pci, address, len(frame)) != frame):
            raise RuntimeError("unexpected firmware descriptor or copied frame")
        spans.append((address, address + len(frame)))
    return ring, head, descriptors


def next_slot(previous, current):
    """Bind a new frame to exactly one new descriptor, including at wraparound."""
    ring, head, descriptors = previous
    pos = 16*head
    if (current[:2] != (ring, (head+1) % 16) or current[2][:pos] != descriptors[:pos] or
            current[2][pos+16:] != descriptors[pos+16:]):
        raise RuntimeError("unexpected ring change after SNP checkpoint")
    return pos


def acknowledge(name, pci, previous):
    step = 1 if previous is None else 2
    current = observe(name, pci, step)
    ack = step
    if previous is not None:
        # Only the next descriptor may change, including at wraparound.
        # Every change after a cooperative cutoff vetoes removal.
        if (current == previous) != (due(name, 1) == due(name, 2)):
            raise RuntimeError("SNP ring change disagrees with frame counts")
        if current != previous:
            _, head, descriptors = previous
            pos = next_slot(previous, current)
            if name in GATED:
                ack = 3
            else:
                # In the late controls both descriptors point at packet B.
                first = 16 * ((head-1) % 16)
                if current[2][pos:pos+16] != descriptors[first:first+16]:
                    raise RuntimeError("unexpected ring change after empty SNP poll")
    pci.command("writeq", ACK, ack)
    return current
