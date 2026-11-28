"""Decode a seeded pre-ExitBootServices Haswell graphics inventory."""

import argparse
import json
from pathlib import Path
import re
import struct
import uuid
import zlib

PREFIXES = {version: f"SRVROS-HSW-EFI-V{version}" for version in (1, 2, 3)}
ESP_NAME = "HSW-EFI.LOG"
CAPACITY = 4096
PCI_IO = "4cf5b200-68b8-4ca5-9eec-b23e3f50029a"
GOP = "9042a9de-23dc-4a38-96fb-7aded080516a"
GUID = r"[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}"
PHASES = dict(enumerate(("pci-handles", "pci-open", "pci-location", "pci-identity",
                        "pci-aperture", "gop-handles", "gop-open", "gop-mode",
                        "protocol-list", "protocol-inventory", "protocol-opens", "receipt"), 1))
CODES = dict(enumerate(("efi-service", "missing-interface", "limit", "duplicate",
                       "invalid-field", "receipt-full"), 1))


def seed(release, nonce, *, version=3):
    if (version not in PREFIXES or not re.fullmatch(r"[0-9a-f]{16}", release) or
            not re.fullmatch(r"[0-9a-f]{32}", nonce)):
        raise ValueError("Invalid EFI inventory release or nonce")
    return f"{PREFIXES[version]} {release} {nonce}\n".encode().ljust(CAPACITY, b"\0")


def compact_rows(framed):
    """Restore rows for the shared inventory checks after validating the binary frame."""
    size, = struct.unpack_from("<H", framed)
    end = 2 + size
    if not size or end + 4 > len(framed) or any(framed[end + 4:]):
        raise ValueError("Invalid compact EFI inventory length or padding")
    checksum, = struct.unpack_from("<I", framed, end)
    if checksum != zlib.crc32(framed[:end]):
        raise ValueError("Invalid compact EFI inventory checksum")

    cursor = 2

    def read(fmt):
        nonlocal cursor
        layout = struct.Struct("<" + fmt)
        if cursor + layout.size > end:
            raise ValueError("Truncated compact EFI inventory record")
        values = layout.unpack_from(framed, cursor)
        cursor += layout.size
        return values

    kind, = read("B")
    encoded_bytes = end + 4
    if kind == 0 and cursor == end:
        return ["absent"], encoded_bytes
    if kind == 1:
        phase, code, status = read("BBQ")
        if cursor != end:
            raise ValueError("Trailing compact EFI failure data")
        return [f"unavailable {phase:02x} {code:02x} {status:016x}"], encoded_bytes
    if kind != 2:
        raise ValueError("Invalid compact EFI inventory kind")
    aperture, = read("Q")
    rows = [f"igd {aperture:x}"]
    guids, guid_set, used = [], set(), set()

    def ref(index):
        if index >= len(guids):
            raise ValueError("Unknown compact EFI GUID reference")
        used.add(index)
        return guids[index]

    while cursor < end:
        tag, = read("B")
        if tag == 0x10:
            guid, = read("16s")
            if guid in guid_set or len(guids) == 256:
                raise ValueError("Invalid compact EFI GUID dictionary")
            guid_set.add(guid)
            guids.append(str(uuid.UUID(bytes_le=guid)))
        elif tag == 0x11:
            handle, guid = read("BB")
            rows.append(f"protocol {handle} {ref(guid)}")
        elif tag == 0x12:
            guid, agent, child, attrs, count = read("BBBBI")
            rows.append(f"open {ref(guid)} {agent} {child} {attrs:x} {count}")
        elif tag == 0x13:
            handle, base, size, stride, console = read("BQIHB")
            rows.append(f"gop {handle} {base:x} {size:x} {stride} {console}")
        elif tag == 0x14:
            handle, guid = read("BB")
            rows.append(f"image {handle} {ref(guid)}")
        elif tag == 0x15:
            handles, gops = read("BB")
            if cursor != end or len(used) != len(guids):
                raise ValueError("Invalid compact EFI inventory completion")
            rows.append(f"complete {handles} {gops}")
            return rows, encoded_bytes
        else:
            raise ValueError("Unknown compact EFI inventory tag")
    raise ValueError("Missing compact EFI inventory completion")


def decode(raw, release, nonce, *, version=None):
    if version is None:
        version = next((number for number, prefix in PREFIXES.items()
                        if raw.startswith((prefix + " ").encode())), None)
        if version is None:
            raise ValueError("Unknown EFI inventory version")
    expected = seed(release, nonce, version=version)
    header = expected.rstrip(b"\0")
    if len(raw) != CAPACITY or not raw.startswith(header):
        raise ValueError("Invalid EFI inventory size or trial identity")
    result = {"release": release, "nonce": nonce, "version": version, "firmware_exclusion": "unverified"}
    if version == 3:
        rows, used_bytes = compact_rows(raw[len(header):])
        result["encoded_bytes"] = len(header) + used_bytes
    else:
        payload = raw[len(header):].rstrip(b"\0")
        body, marker, checksum = payload.rpartition(b"end ")
        if not marker or not re.fullmatch(rb"[0-9a-f]{8}\n", checksum) or zlib.crc32(body) != int(checksum, 16):
            raise ValueError("Incomplete EFI inventory or invalid checksum")
        rows = body.decode("ascii").splitlines()
    if rows == ["absent"]:
        return {**result, "status": "absent"}
    if version == 1 and len(rows) == 1 and (row := re.fullmatch(r"unavailable ([A-Za-z][A-Za-z0-9]*)", rows[0])):
        return {**result, "status": "unavailable", "reason": row[1]}
    if version >= 2 and len(rows) == 1 and rows[0].startswith("unavailable "):
        row = re.fullmatch(r"unavailable ([0-9a-f]{2}) ([0-9a-f]{2}) ([0-9a-f]{16})", rows[0])
        if not row:
            raise ValueError("Malformed EFI inventory failure")
        phase, code, status = (int(part, 16) for part in row.groups())
        if phase not in PHASES or code not in CODES or (code == 1) != bool(status):
            raise ValueError("Invalid EFI inventory failure")
        return {**result, "status": "unavailable", "phase_id": phase, "phase": PHASES[phase],
                "error_code": code, "reason": CODES[code], "efi_status": status}

    first = re.fullmatch(r"igd ([1-9a-f][0-9a-f]{0,15})", rows[0]) if rows else None
    last = re.fullmatch(r"complete (\d{1,2}) (\d{1,2})", rows[-1]) if len(rows) >= 2 else None
    if not first or not last:
        raise ValueError("Missing EFI inventory begin or completion")
    aperture, count, gops = int(first[1], 16), int(last[1]), int(last[2])
    if aperture & 0xfffffff or not 1 <= count <= 24 or gops > 16:
        raise ValueError("Out-of-range EFI inventory summary")

    protocols = {index: [] for index in range(1, count + 1)}
    opens, modes, images = [], {}, {}
    for row in rows[1:-1]:
        if item := re.fullmatch(rf"protocol (\d{{1,2}}) ({GUID})", row):
            index, guid = int(item[1]), item[2]
            if index not in protocols or guid in protocols[index] or len(protocols[index]) >= 32:
                raise ValueError("Unexpected handle protocol")
            protocols[index].append(guid)
        elif item := re.fullmatch(rf"open ({GUID}) (\d{{1,2}}) (\d{{1,2}}) (8|10|30) (\d{{1,10}})", row):
            guid, agent, child = item[1], int(item[2]), int(item[3])
            attributes, open_count = int(item[4], 16), int(item[5])
            if agent not in protocols or child not in protocols or not 1 <= open_count <= 0xffffffff:
                raise ValueError("Unexpected EFI driver relationship")
            opens.append(dict(protocol=guid, agent=agent, controller=child,
                              attributes=attributes, count=open_count))
        elif item := re.fullmatch(r"gop (\d{1,2}) ([0-9a-f]{1,16}) ([0-9a-f]{1,8}) (\d{4}) ([01])", row):
            index, address, length, stride, console = int(item[1]), int(item[2], 16), int(item[3], 16), int(item[4]), int(item[5])
            if (index not in protocols or index in modes or not 1366 <= stride <= 8192 or
                    not 0 <= address - aperture < 0x10000000 or
                    not 0 < length <= 0x10000000 - (address - aperture)):
                raise ValueError("Unexpected EFI panel mode")
            modes[index] = dict(base=address, size=length, stride=stride, console=bool(console))
        elif item := re.fullmatch(rf"image (\d{{1,2}}) ({GUID})", row):
            index = int(item[1])
            if index == 1 or index not in protocols or index in images:
                raise ValueError("Unexpected EFI driver image")
            images[index] = item[2]
        else:
            raise ValueError("Unknown EFI inventory row")

    open_keys = [(record["protocol"], record["agent"], record["controller"], record["attributes"]) for record in opens]
    if (not all(protocols.values()) or PCI_IO not in protocols[1] or len(modes) != gops or
            any(GOP not in protocols[index] for index in modes) or
            sum(mode["console"] for mode in modes.values()) > 1 or
            len(set(open_keys)) != len(open_keys) or
            any(record["protocol"] not in protocols[1] or
                sum(other["protocol"] == record["protocol"] for other in opens) > 16
                for record in opens)):
        raise ValueError("Inconsistent EFI inventory")
    return {**result, "status": "observed", "aperture": aperture, "protocols": protocols,
            "modes": modes, "opens": opens, "images": images}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=Path)
    parser.add_argument("release")
    parser.add_argument("nonce")
    args = parser.parse_args()
    print(json.dumps(decode(args.receipt.read_bytes(), args.release, args.nonce), indent=2))
