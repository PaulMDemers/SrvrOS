"""Offline BCM4360 AER read rehearsal and conventional TLP header decoder.

Inputs are archived SrvrOS logs or numeric PCI configuration dwords in
ascending offset order (not a byte stream). No native PCI backend.
References: Linux include/uapi/linux/pci_regs.h and drivers/pci/pcie/tlp.c,
cocotbext-pcie core/tlp.py unpack_header.
"""
import argparse
import json
from pathlib import Path

import pro112_efipci
from pro112_binding import require

PORT = "00:1c.2"
CARD = "02:00.0"
LOG = (0x11c, 0x120, 0x124, 0x128)
AER = {"header": 0x13c10001, "ue": 0x8000, "mask": 0, "severity": 0x62030,
       "ce": 0x2000, "ce_mask": 0x2000, "control": 0xaf}
PORT_FIELDS = {0: 0x8c148086, 8: 0x060400d5, 0x18: 0x20200, 0x40: 0x01428010,
               0x50: 0x70110043}
CARD_FIELDS = {0: 0x43a014e4, 4: 0x08100402, 8: 0x02800003, 0x2c: 0x0134106b,
               0xac: 0x20010, 0xb4: 0x123c10, 0xbc: 0x10110143,
               **{0x100 + 4*i: v for i, v in enumerate(AER.values())}}


def dword(value):
    require(type(value) is int and 0 <= value < 0xffffffff, "missing or ambiguous dword")
    return value


def bdf(rid):
    return f"{rid >> 8:02x}:{(rid >> 3) & 31:02x}.{rid & 7}"


def decode(words):
    """Conservative subset. Never use the unused fourth word of a 3DW header."""
    require(len(words) == 4, "need exactly four header dwords")
    a, b, c, d = map(dword, words)
    if not (a or b or c or d):
        return {"status": "empty"}
    fmt, kind = a >> 29, (a >> 24) & 31
    result = dict(status="unsupported", fmt=fmt, type=kind)
    # Only the conventional 8-bit tag, no TPH, extended tags or translation.
    if fmt > 3 or a & ((1 << 23) | (1 << 19) | (1 << 17) | (3 << 10)):
        return result
    length = a & 0x3ff
    if kind == 10 and fmt in (0, 2):
        status = (b >> 13) & 7
        if c & 0x80 or (fmt == 0 and length) or (fmt == 2 and status) or status not in (0, 1, 2, 4):
            return dict(result, status="malformed")
        return dict(status="candidate", packet="CplD" if fmt else "Cpl",
                    completer=bdf(b >> 16), requester=bdf(c >> 16), tag=(c >> 8) & 255,
                    completion_status=status, lower_address=c & 127,
                    length_dw=(length or 1024) if fmt else 0, byte_count_field=b & 4095)
    if kind not in (0, 2, 4, 5) or (kind and fmt & 1):
        return result
    first, last = b & 15, (b >> 4) & 15
    if (length == 1 and last) or (length != 1 and not (first and last)):
        return dict(result, status="malformed")
    request = dict(status="candidate", requester=bdf(b >> 16), tag=(b >> 8) & 255,
                   first_be=first, last_be=last, length_dw=length or 1024)
    op = "Wr" if fmt & 2 else "Rd"
    if kind:
        if length != 1 or c & 3:
            return dict(result, status="malformed")
        if kind == 2:
            return dict(request, packet="IO"+op, address=hex(c))
        if c & 0xf000:
            return dict(result, status="malformed")
        return dict(request, packet="Cfg"+op+str(kind-4), target=bdf(c >> 16),
                    register=hex(c & 0xffc))
    address = (c << 32 | d) if fmt & 1 else c
    if address & 3 or (address & 4095) + request["length_dw"] * 4 > 4096:
        return dict(result, status="malformed")
    return dict(request, packet="M"+op, address=hex(address))


def rehearse(read, rp, *, fence_verified):
    """Fixture callback only. Check the route, Command and AER around both copies."""
    require(fence_verified is True and rp in (0x10000e, 0x11000e), "missing fence or RP03 profile")

    def guard():
        for device, fields in ((PORT, {**PORT_FIELDS, 0x48: rp}), (CARD, CARD_FIELDS)):
            for offset, expected in fields.items():
                require(dword(read(device, offset)) == expected, f"guard {device} +{offset:#x}")

    guard()
    first = [dword(read(CARD, offset)) for offset in LOG]
    guard()
    second = [dword(read(CARD, offset)) for offset in LOG]
    guard()
    require(first == second, "changing header")
    return decode(first)


def qualify(folder, release):
    """Replay the actual preconditions, without inventing missing post-fence reads."""
    x = pro112_efipci.verify(folder, release)
    efi = x["efi"]
    require(efi["changed_to_ecam"] == [] and not efi["changed_to_kernel"] and
            x["handoff"]["differences"] == [[], []], "incomplete or changed EFI evidence")
    port = x["boundaries"][PORT]["before"]
    ep = x["boundaries"][CARD]["before"]
    rp = int(port["device"], 16)
    require(rp in (0x10000e, 0x11000e) and int(port["link"], 16) == PORT_FIELDS[0x50], "RP03")
    # The WLAN verifier has checked continuity and order of both PCI dumps.
    # Match the complete pre-fence values, including capability upper halves.
    boot = (folder / "boot.log").read_text().splitlines()
    for bus, fields in ((0, {**PORT_FIELDS, 0x48: rp}),
                        (2, {**CARD_FIELDS, 4: 0x08100006})):
        for offset, value in fields.items():
            if offset > 0x100 and offset not in (0x104, 0x110):
                continue  # Other AER fields are in the bracketing snapshots.
            row = f"pro112-wlan: pass=1 bus={bus} offset={offset:#018x} value={value:#018x}"
            require(row in boot, f"archived PCI profile {bus} +{offset:#x}")
    require(ep["command"] == "0x8100006" and ep["device"] == "0x123c10" and
            ep["link"] == "0x10110143", "endpoint profile")
    require(all(int(ep[k], 16) == v for k, v in AER.items()), "foreign or changed AER layout")
    fence = x["fence"]
    require(fence["held_until_exit_check"] and fence["command_after"] == "0x0402" and
            not fence["attach"], "missing PCI fence")
    return dict(release=release, rp03_status=hex(rp >> 16), first_error_bit=int(ep["control"], 16) & 31,
                offsets=list(map(hex, LOG)), archived_prerequisites="matched",
                post_fence_guard="requires fresh reads", header_captured=False,
                physical_access_qualified=False, engine_idle_proven=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="mode", required=True)
    commands.add_parser("decode").add_argument("words", nargs=4, type=lambda w: int(w, 16))
    archived = commands.add_parser("qualify")
    archived.add_argument("session", type=Path)
    archived.add_argument("release")
    args = parser.parse_args()
    try:
        print(json.dumps(decode(args.words) if args.mode == "decode" else
                         qualify(args.session, args.release), indent=2))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
