"""Strict, offline Pro11,2 ACPI inventory model. Addresses are dictionary keys only.

Layout reference: ACPICA actbl.h and actbl1.h. No AML evaluation, operation
regions, error blocks, notification vectors or acknowledgment registers used.
"""
import json
from pathlib import Path
import re
import struct
import sys

from pro112_binding import require
import pro112_services as services

ROOT_PORT = (0, 0, 28, 2)
ENDPOINT = (0, 2, 0, 0)
# Fixed part including source header. Each IA bank adds 28 bytes.
LENGTH = {0: 40, 1: 48, 2: 20, 6: 48, 7: 44, 8: 56, 9: 64, 10: 92, 11: 48}
MAX_TABLE = 1 << 20
MAX_SLOTS = 128
MAX_SOURCES = 256


def sdt(raw):
    require(type(raw) is bytes and 36 <= len(raw) <= MAX_TABLE and
            struct.unpack_from("<I", raw, 4)[0] == len(raw) and not sum(raw) % 256,
            "invalid SDT length or checksum")
    require(re.fullmatch(rb"[A-Z0-9_! ]{4}", raw[:4]), "invalid signature")
    return raw[:4].decode("ascii")


def notify(data, pos):
    kind, length, flags = struct.unpack_from("<BBH", data, pos)
    require(kind <= 11 and length == 28 and flags & ~63 == 0, "unsupported notification")
    return kind


def aer(data, kind):
    bus, dev, fn, control, reserved = struct.unpack_from("<I4H", data, 16)
    require(not reserved, "reserved AER field")
    glob = bool(data[6] & 2)
    if glob:
        # Location fields have no routing authority for a global source.
        target, scope = None, {6: "all-root-ports", 7: "all-endpoints", 8: "all-bridges"}[kind]
    else:
        require(bus < 1 << 24 and dev < 32 and fn < 8, "invalid PCI location")
        location = (bus >> 8, bus & 255, dev, fn)
        target = "%04x:%02x:%02x.%x" % location
        if location in (ROOT_PORT, ENDPOINT):
            require((kind, location) in ((6, ROOT_PORT), (7, ENDPOINT)), "route/type conflict")
            scope = "RP03" if kind == 6 else "BCM4360"
        else:
            scope = "other"
    ue, severity, ce, caps = struct.unpack_from("<4I", data, 28)
    fields = dict(scope=scope, target=target, device_control=control,
                  ue_mask=ue, severity=severity, ce_mask=ce, capabilities=caps)
    if kind == 6:
        fields["root_command"] = struct.unpack_from("<I", data, 44)[0]
    if kind == 8:
        fields["secondary"] = list(struct.unpack_from("<3I", data, 44))
    return fields


def gas(data, pos):
    # Describe the register only. Never follow the address.
    space, width, offset, access, address = struct.unpack_from("<4BQ", data, pos)
    require(access <= 4, "reserved GAS access size")
    return dict(space=space, width=width, offset=offset, access=access, address=hex(address))


def decode(raw):
    require(sdt(raw) == "HEST" and raw[8] == 1 and len(raw) >= 40, "unsupported HEST")
    count, = struct.unpack_from("<I", raw, 36)
    require(count <= MAX_SOURCES, "source budget")
    cursor = 40
    sources = {}
    for _ in range(count):
        require(cursor + 4 <= len(raw), "short source header")
        kind, sid = struct.unpack_from("<HH", raw, cursor)
        require(kind in LENGTH and sid != 0xffff and sid not in sources, "unknown type or invalid ID")
        end = cursor + LENGTH[kind]
        require(end <= len(raw), "short source")
        data = raw[cursor:end]
        row = dict(type=kind, id=sid)
        if kind == 2:
            require(not any(data[4:8]), "reserved NMI field")
        else:
            require(data[7] in (0, 1), "invalid enable")
            row["enabled"] = bool(data[7])
        if kind in (9, 10):
            related, = struct.unpack_from("<H", data, 4)
            length, = struct.unpack_from("<I", data, 60)
            require(not data[6] and length >= 20, "generic status descriptor")
            row.update(related=None if related == 0xffff else related,
                       notification=notify(data, 32), block_length=length,
                       status_register=gas(data, 20))
            if kind == 10:
                preserve, write = struct.unpack_from("<QQ", data, 76)
                row.update(ack_register=gas(data, 64), ack_preserve=hex(preserve),
                           ack_write=hex(write))
        elif kind != 2:
            flags = data[6]
            require(not any(data[4:6]) and not flags & ~(7 if kind in (6, 7, 8) else 5),
                    "reserved source fields")
            row.update(firmware_first=bool(flags & 1), ghes_assist=bool(flags & 4))
            if kind in (6, 7, 8):
                row.update(aer(data, kind))
            else:
                if kind != 0:
                    row["notification"] = notify(data, 16)
                index = 32 if kind == 0 else 44
                banks = data[index]
                require(not any(data[index+1:]) and end + 28*banks <= len(raw), "bank bounds")
                row["banks"] = []
                for _ in range(banks):
                    number, clear, fmt, reserved = raw[end:end+4]
                    require(number not in row["banks"] and clear <= 1 and fmt <= 2 and not reserved,
                            "invalid machine check bank")
                    row["banks"].append(number)
                    end += 28
        sources[sid] = row
        cursor = end
    require(cursor == len(raw), "unconsumed HEST bytes")
    for entry in sources.values():
        ref = entry.get("related")
        if ref is not None:
            require(ref in sources and sources[ref]["type"] not in (9, 10), "unresolved generic source")
            entry["related_scope"] = sources[ref].get("scope", "non-PCI")
    return list(sources.values())


def inventory(memory, address):
    """Validate a closed set of immutable table images, starting at the RSDP."""
    require(type(memory) is dict and len(memory) <= MAX_SLOTS + 5, "table budget")
    high = total = 0
    require(all(type(p) is int for p in memory), "address type")
    for p in sorted(memory):
        raw = memory[p]
        require(type(raw) is bytes and 0 < len(raw) <= MAX_TABLE and p > 0 and p >= high
                and p + len(raw) <= 1 << 64, "overlap or address bounds")
        high = p + len(raw)
        total += len(raw)
    require(total <= 8 << 20, "archive budget")
    visited = set()

    def take(p):
        require(type(p) is int and p in memory and p not in visited, "missing, duplicate or cyclic pointer")
        visited.add(p)
        return memory[p]

    rsdp = take(address)
    require(len(rsdp) in (20, 36) and rsdp[:8] == b"RSD PTR " and not sum(rsdp[:20]) % 256,
            "RSDP prefix")
    rsdt, = struct.unpack_from("<I", rsdp, 16)
    xsdt = 0
    if rsdp[15] == 2:
        require(len(rsdp) == 36 and not sum(rsdp) % 256 and not any(rsdp[33:]), "extended RSDP")
        length, xsdt = struct.unpack_from("<IQ", rsdp, 20)
        require(length == 36, "RSDP length")
    else:
        require(rsdp[15] == 0 and len(rsdp) == 20, "unsupported RSDP")
    roots = {}
    for p, sig, size in ((xsdt, "XSDT", 8), (rsdt, "RSDT", 4)):
        if not p:
            continue
        raw = take(p)
        require(sdt(raw) == sig and (len(raw)-36) % size == 0, "root signature or alignment")
        slots = [v for v, in struct.iter_unpack("<Q" if size == 8 else "<I", raw[36:])]
        require(0 < len(slots) <= MAX_SLOTS and len(set(slots)) == len(slots) and 0 not in slots,
                "invalid root slots")
        roots[sig] = slots
    require(roots, "missing root")
    children = next(iter(roots.values()))
    require(all(set(v) == set(children) for v in roots.values()), "conflicting roots")
    entries = []
    fadt = hest = None
    for p in children:
        raw = take(p)
        sig = sdt(raw)
        require(sig not in ("RSDT", "XSDT", "DSDT", "FACS"), "misplaced table")
        if sig == "FACP":
            require(fadt is None, "duplicate FADT")
            fadt = raw
        if sig == "HEST":
            require(hest is None, "duplicate HEST")
            hest = decode(raw)
        entries.append(dict(signature=sig, length=len(raw), address=hex(p)))
    require(fadt is not None and len(fadt) >= 148 and fadt[8] == 5, "Pro11,2 FADT required")
    for i, sig in enumerate(("FACS", "DSDT")):
        legacy, = struct.unpack_from("<I", fadt, 36+4*i)
        extended, = struct.unpack_from("<Q", fadt, 132+8*i)
        require(not legacy or not extended or legacy == extended, "FADT pointers disagree")
        raw = take(extended or legacy)
        if sig == "FACS":
            require(raw[:4] == b"FACS" and len(raw) == 64 and int.from_bytes(raw[4:8], "little") == 64,
                    "invalid FACS")
        else:
            require(sdt(raw) == sig, "invalid DSDT")
    require(visited == memory.keys(), "unreferenced table")
    rows = hest or []
    # Keep disabled and unrelated entries visible. Never infer ownership from silence.
    route = [r for r in rows if r.get("scope") in
             ("BCM4360", "RP03", "all-endpoints", "all-root-ports")]
    overlaps = {}
    for name, glob in (("RP03", "all-root-ports"), ("BCM4360", "all-endpoints")):
        ids = [r["id"] for r in route if r["scope"] in (name, glob)]
        if len(ids) > 1:
            overlaps[name] = ids
    return dict(roots=list(roots), entries=entries, tables_visited=len(visited),
                hest_present=hest is not None, sources=rows, overlapping_sources=overlaps,
                route_firmware_first=[r["id"] for r in route if r["firmware_first"]],
                route_disabled=[r["id"] for r in route if not r["enabled"]],
                route_assist=[r["id"] for r in route if r["ghes_assist"]],
                generic_sources=[r["id"] for r in rows if r["type"] in (9, 10)],
                firmware_first_excluded=False, native_clear_qualified=False,
                attachment=False, dma_grant=False)


def checksum(raw, index):
    raw[index] = 0
    raw[index] = -sum(raw) & 255
    return bytes(raw)


def reconstruct(folder, text):
    """Rebuild only a hypothetical root from the journal's static metadata."""
    rows, _ = services.tables(folder)
    services.journal(text, rows)
    files = {services.describe(p.read_bytes()): p.read_bytes() for p in folder.glob("*.dat")}
    memory = {}
    children = []
    for line in text.split("ACPI: Dynamic OEM Table Load:", 1)[0].splitlines():
        m = re.fullmatch(r"ACPI: (\w{4}) 0x([0-9A-F]+) ([0-9A-F]{6})(?: \(v\w+\s+\S+\s+(\S+).*)?", line)
        if not m:
            continue
        sig, location, length, name = m.groups()
        p = int(location, 16)
        if sig == "RSDP":
            address = p
        elif sig == "XSDT":
            base = p
        else:
            key = (sig, int(length, 16), name or "")
            require(key in files, "missing child")
            memory[p] = files[key]
            if sig not in ("DSDT", "FACS"):
                children.append(p)
    require(len(memory) == 18 and address != base and address not in memory and base not in memory,
            "inconsistent journal addresses")
    root = bytearray(36 + 8*len(children))
    struct.pack_into("<4sIB", root, 0, b"XSDT", len(root), 1)
    struct.pack_into("<16Q", root, 36, *children)
    memory[base] = checksum(root, 9)
    rsdp = bytearray(36)
    struct.pack_into("<8s7xBIIQ", rsdp, 0, b"RSD PTR ", 2, 0, 36, base)
    rsdp[8] = -sum(rsdp[:20]) & 255
    memory[address] = checksum(rsdp, 32)
    return dict(synthetic_rsdp_xsdt=True, native_root_verified=False, dynamic_tables_included=False,
                model=inventory(memory, address))


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--hest":
        with Path(sys.argv[2]).open("rb") as stream:
            print(json.dumps(decode(stream.read(MAX_TABLE + 1)), indent=2))
    elif len(sys.argv) != 3:
        sys.exit("usage: pro112_hest.py ACPI_ARCHIVE UBUNTU_JOURNAL_CAT | --hest HEST.dat")
    else:
        print(json.dumps(reconstruct(Path(sys.argv[1]), Path(sys.argv[2]).read_text()), indent=2))
