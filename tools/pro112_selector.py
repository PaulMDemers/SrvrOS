"""Verify a Pro11,2 fixed ChipCommon read with unchanged PCI windows."""
import json
import re
import sys
from pathlib import Path

import pro112_barmap
import pro112_fence
from pro112_binding import require

FIELDS = ("80", "70", "74", "78", "84")
ROW = re.compile(r"pro112-selector: phase=([0-3])" +
                 "".join(f" w{k}=0x00000000([0-9a-f]{{8}})" for k in FIELDS) +
                 r" stable=1 writes=0")
CHIP = "pro112-cc: fixed=12288 id=0x0000000015034360 erom=0x000000001810a000 loads=2 writes=0"
CLEAN = pro112_barmap.DONE.replace("loads=0", "loads=2")


def receipt(text, final):
    lines = [line for line in text.splitlines() if line.startswith(
        ("pro112-selector:", "pro112-cc:", "pro112-barmap:", "pro112-fence"))]
    require(len(lines) == (12 if final else 9), "missing or duplicate selector evidence")
    values = None
    for phase, index in enumerate([1, 3, 5] + ([10] if final else [])):
        m = ROW.fullmatch(lines[index])
        require(lines[index-1].startswith(f"pro112-fence-state: phase={phase} ") and
                m and int(m[1]) == phase, "selector bracket")
        sample = tuple(int(w, 16) for w in m.groups()[1:])
        require(0xffffffff not in sample and not (sample[0] & 4095) and
                (values is None or sample == values), "invalid or changed selector")
        values = sample
    require(lines[6].startswith("pro112-fence: writes=1 ") and lines[7:9] == [CHIP, CLEAN] and
            (not final or lines[-1].startswith("pro112-fence-end: ")), "fixed read or cleanup")
    return dict(zip(FIELDS, map(hex, values)))


def verify(folder):
    result = pro112_fence.verify(folder)
    boot = receipt((folder / "boot.log").read_text(), False)
    require(boot == receipt((folder / "exit.log").read_text(), True), "boot and exit disagree")
    result["selector"] = dict(pci_offsets_hex=boot, fixed_id="0x15034360", chip="0x4360",
                              revision=3, erom_pointer="0x1810a000", loads=2,
                              selector_writes=0, rom_followed=False, attach=False)
    result["barmap"] = dict(pages=[8, 512], verified=True, frames_freed=3,
                            invalidations=1040, aliases_remaining=0, register_loads=2, attach=False)
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
