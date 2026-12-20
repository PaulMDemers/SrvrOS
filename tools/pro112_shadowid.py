"""Report shadow identity separately from the PCI identity and STA admission."""
import json
import re
import sys
from pathlib import Path

import pro112_ccinfo as cc
import pro112_fence
from pro112_boardid import PROFILE
from pro112_binding import require

HEADER = "pro112-shadowid: complete=1 guards=4 words=10 writes=0 attach=0"
ROW = re.compile(r"pro112-shadowid-data: pass=([01]) product=0x000000000000([0-9a-f]{4}) "
                 r"vendor=0x000000000000([0-9a-f]{4}) revision=0x000000000000([0-9a-f]{4})")


def receipt(text, final):
    lines = [s for s in text.splitlines() if s.startswith(("pro112-shadowid", "pro112-boardid"))]
    require(len(lines) == 3 and lines[0] == HEADER, "incomplete shadow observation")
    rows = []
    for i, line in enumerate(lines[1:]):
        m = ROW.fullmatch(line)
        require(m and int(m[1]) == i, "bad observation order or width")
        rows.append(m.groups()[1:])
    product, vendor, rev = rows[0]
    require(rows[0] == rows[1] and rev not in ("0000", "ffff"), "unstable or invalid revision")
    clean = cc.selector.CLEAN
    block = "\n".join([*lines, clean.replace("loads=2", "loads=26")])
    require(block in text, "shadow count or cleanup")
    status = cc.receipt(text.replace(block, clean.replace("loads=2", "loads=12")), final)
    require(all(status[k] == hex(v) for k, v in zip(cc.FIELDS, PROFILE)), "ChipCommon profile")
    pair = f"{vendor}:{product}"
    return dict(ccinfo=status, signature="0x0634", format=11, pci_subsystem="106b:0134",
                shadow_subsystem=pair, matches_pci=pair == "106b:0134",
                ids_populated=all(x not in ("0000", "ffff") for x in (vendor, product)),
                revision="0x"+rev, passes=2, shadow_loads=10, controller_guards=4,
                total_loads=26, mmio_writes=0, attach=False, crc_verified=False)


def verify(folder):
    evidence = pro112_fence.verify(folder)
    sample = receipt((folder/"boot.log").read_text(), False)
    require(sample == receipt((folder/"exit.log").read_text(), True), "shadow exit mismatch")
    evidence["shadowid"] = sample
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
