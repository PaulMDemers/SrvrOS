"""Verify paired root inventory receipts independently of Ubuntu ACPI exports."""
import json
from pathlib import Path
import re
import sys

import pro112_efilog
from pro112_binding import require


def inventory(boot, final):
    def rows(text):
        lines = text.splitlines()
        selected = [s for s in lines if s.startswith("pro112-root")]
        require(selected and lines.index("pro112-tlp: stable=1 guards=3 reads=8 writes=0 attach=0")
                < lines.index(selected[0]), "missing or misplaced walk")
        return selected

    records = rows(boot)
    require(records == rows(final) and len(records) >= 8 and
            final.index(records[-1]) < final.index("pro112-fence-state: phase=3 "), "exit drift")
    match = re.fullmatch(r"pro112-roots: pass=0 error=0 tables=(\d+) slots=(\d+) bytes=(\d+)", records[0])
    require(match and records[1] == records[0].replace("pass=0", "pass=1"), "incomplete passes")
    count, slots, size = map(int, match.groups())
    require(1 <= slots <= 128 and count in (slots+4, slots+5) and len(records) == count+3,
            "inventory counts")
    tables = []
    ranges = []
    names = []
    for index, line in enumerate(records[2:-1]):
        match = re.fullmatch(f"pro112-root-table: index={index} " +
                             r"sig=0x([0-9a-f]{16}) pa=0x([0-9a-f]{16}) length=(\d+)", line)
        require(match, "table order")
        sig, pa, length = int(match[1], 16), int(match[2], 16), int(match[3])
        require(sig <= 0xffffffff, "signature width")
        name = sig.to_bytes(4, "little").decode("ascii")
        require(name.isprintable() and length >= 36, "table header")
        if name == "FACS":
            require(length == 64 and 0x7ad13000 <= pa <= 0x7ad53000-length, "NVS")
        else:
            require(0x7ad5f000 <= pa <= 0x7ad8f000-length, "ACPI range")
        require(all(pa >= end or pa+length <= start for start, end in ranges), "overlap")
        ranges.append((pa, pa+length))
        names.append(name)
        tables.append(dict(signature=name, address=hex(pa), length=length))
    require(size == sum(t["length"] for t in tables) <= 0x31000, "byte count")
    require(names[0] == "RSD " and tables[0]["length"] == 36 and names[-2:] == ["FACS", "DSDT"],
            "RSDP or FADT chain")
    roots = names[1:count-slots-2]
    require(roots in (["XSDT"], ["RSDT"], ["XSDT", "RSDT"]), "root list")
    for i, name in enumerate(roots, 1):
        require(tables[i]["length"] == 36+slots*(8 if name == "XSDT" else 4), "root length")
    children = names[1+len(roots):-2]
    require(not set(children).intersection(("XSDT", "RSDT", "DSDT", "FACS", "RSD ")) and
            children.count("FACP") == 1 and tables[names.index("FACP")]["length"] >= 148,
            "invalid child set")
    hest = children.count("HEST")
    require(hest <= 1 and (not hest or tables[names.index("HEST")]["length"] >= 40) and
            records[-1] == f"pro112-roots: matched=1 hest={hest} writes=0 attach=0", "HEST receipt")
    return dict(roots=roots, slots=slots, bytes=size, tables=tables, matched=True,
                hest_present=bool(hest), firmware_first_excluded=False, native_clear_qualified=False)


def verify(folder, release):
    paired = pro112_efilog.verify(folder, release)
    result = inventory(*[(folder / name).read_text() for name in ("boot.log", "exit.log")])
    return dict(release=release, fence_held=paired["fence_held"], inventory=result)


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1]), sys.argv[2]), indent=2))
