"""Decode the dedicated Pro11,2 include-all sample. No hardware access."""
import argparse
import json
from pathlib import Path

# A separate format keeps every existing Air and Pro observation closed
# to additional registers and rejects short or substituted receipts.
EXTRA = (0x34, 0x84, 0x80, 0x84, 0x8c, 0x88, 0x8c, 0x94, 0x90, 0x94,
         0xbc, 0xb8, 0xbc, 0x34, 0x1c)


def decode(rows):
    from haswell_vtd_read_lifetime_audit import sample_words
    if len(rows) != 27 or tuple(off for off, _ in rows[12:]) != EXTRA:
        raise ValueError("include-all register order")
    sample_words(rows[:12])
    v = [value for _, value in rows]
    if any(type(n) is not int or not 0 <= n < 0xffffffff for n in v):
        raise ValueError("unavailable word")
    if v[:8] != [0x41000000, 0x10, 0xd20080, 0x20660462, 0xd20080, 0, 0xf010da, 0]:
        raise ValueError("Pro include-all capability or status")
    if not 0 < (v[8] << 32 | v[9]) < 1 << 39 or v[9] & 4095:
        raise ValueError("unexpected root register")
    if v[26] != v[0] or v[12] != v[25]:
        raise ValueError("status changed")
    raw = {"FSTS": v[12]}
    for name, index in (("IQH", 13), ("IQT", 16), ("IQA", 19), ("IRTA", 22)):
        if v[index] != v[index+2]:
            raise ValueError("torn "+name)
        raw[name] = v[index] << 32 | v[index+1]
    return {"registers": {k: hex(n) for k, n in raw.items()},
            "fault_status_nonzero": bool(raw["FSTS"]),
            "queue_offsets_equal": raw["IQH"] == raw["IQT"],
            "queue_address_nonzero": bool(raw["IQA"] & ~4095),
            "interrupt_table_address_nonzero": bool(raw["IRTA"] & ~4095),
            "firmware_release_proven": False, "prior_work_drained": False,
            "continuous_isolation_proven": False, "writes_authorized": False}


def table_layout(rows, catalog):
    """Bound register-reported extents only. Never follow a firmware pointer."""
    snapshot = decode(rows)
    root = (rows[8][1] << 32) | rows[9][1]
    irta = int(snapshot["registers"]["IRTA"], 16)
    base = irta & ~4095
    entries = 1 << ((irta & 15) + 1)
    length = entries * 16

    def reserved(start, size):
        # Require unambiguous coverage by type 1 across the whole extent.
        if not start or start + size > 1 << 39:
            return False
        end = start + size
        position = start
        for address, count, kind in sorted(catalog):
            if address >= end or address + count <= start:
                continue
            if kind != 1 or max(address, start) != position:
                return False
            position = min(address + count, end)
        return position == end

    distinct = bool(base and (base + length <= root or root + 4096 <= base))
    root_reserved = reserved(root, 4096)
    ir_reserved = reserved(base, length)
    queue_zero = all(int(snapshot["registers"][k], 16) == 0 for k in ("IQA", "IQH", "IQT"))
    return dict(root_page_reserved=root_reserved, interrupt_extent_reserved=ir_reserved,
                interrupt_entries=entries, interrupt_bytes=length, distinct_extents=distinct,
                queue_registers_zero=queue_zero,
                matches_returned_layout=(root_reserved and ir_reserved and irta & 4095 == 7 and
                                         base + length == root and queue_zero and
                                         not snapshot["fault_status_nonzero"]),
                cold_install_eligible=False, table_contents_verified=False,
                firmware_release_proven=False, writes_authorized=False)


MARKERS = ("boot.log", "exit.log", "pro112-ecam:", "pro112-aer-end:", "pro112-peer:",
           "hsw-sample-ref:", "pro112-wlan: baseline=", "pro112-wlan: saving baseline",
           "pro112-vtdstate:")


def verify_return(root, archive, *, census=False):
    from pro112_peer import verify
    markers = MARKERS + (("pro112-census:",) if census else ())
    return inventory_return(root, archive, markers,
                            lambda folder: verify(folder, sample=True, vtd_state=True, census=census))


def inventory_return(root, archive, markers, verify_session):
    from pro112_binding import require
    from pro112_return_audit import PayloadAudit, return_evidence

    class InventoryAudit(PayloadAudit):
        required = frozenset(markers)

    folder, run, logs, live, replay, after, verdict = return_evidence(root)
    require(verdict == "matched" and run["transition"] == "reboot", "unverified warm return")
    require(tuple(run["expected_receipts"]) == markers, "wrong inventory receipt set")
    pair = Path(__file__).with_name("fixtures") / "pro112-ubuntu-pci-pair.txt"
    require((root / "ubuntu-pair.txt").read_bytes() == pair.read_bytes(), "changed PCI pair")
    result = verify_session(folder)
    require(result["sample"]["session"] == live["session"], "wrong native session")
    payloads = InventoryAudit(archive)
    payloads.record(run, after["boot_id"], logs, live["observed_receipts"], replay["observed_receipts"])
    require(not payloads.missing, "missing inventory marker")
    return dict(observation=result, payloads=payloads.report(), ubuntu_service=verdict)


if __name__ == "__main__":
    from pro112_peer import verify
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path, help="audit a complete return and both archived releases")
    args = parser.parse_args()
    data = (verify_return(args.folder, args.payloads) if args.payloads is not None
            else verify(args.folder, sample=True, vtd_state=True))
    print(json.dumps(data, indent=2))
