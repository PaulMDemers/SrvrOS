"""Verify only passive D11 wrapper evidence. Never infer core readiness."""
import json
import re
import sys
from pathlib import Path

import pro112_ccinfo as cc
import pro112_fence
from pro112_boardid import PROFILE
from pro112_binding import require

HEADER = "pro112-d11state: ok=1 loads=8 writes=0 attach=0"
ROW = re.compile(r"pro112-d11state-data: pass=([01]) before=0x0000000000000000 "
                 r"control=0x000000000000000([01]) iost=0x000000000000([0-9a-f]{4}) "
                 r"after=0x0000000000000000")


def receipt(text, final):
    rows = [line for line in text.splitlines() if line.startswith(
        ("pro112-d11state", "pro112-switch", "pro112-boardid", "pro112-fullrom",
         "pro112-shadowid", "pro112-erom", "pro112-pciepi"))]
    require(len(rows) == 3 and rows[0] == HEADER, "missing or mixed D11 evidence")
    samples = []
    for i, row in enumerate(rows[1:]):
        m = ROW.fullmatch(row)
        require(m and int(m[1]) == i, "unexpected D11 reset status, order or width")
        samples.append((int(m[2]), int(m[3], 16)))
    reset, iost = samples[0]
    require(samples[0] == samples[1] and iost not in (0xffff, 0xdead), "unstable or dead D11")
    clean = cc.selector.CLEAN
    block = "\n".join([*rows, clean.replace("loads=2", "loads=20")])
    require(block in text, "D11 count or cleanup")
    sample = cc.receipt(text.replace(block, clean.replace("loads=2", "loads=12")), final)
    require(all(sample[k] == hex(v) for k, v in zip(cc.FIELDS, PROFILE)), "ChipCommon profile")
    return dict(ccinfo=sample, passes=2, reset_status=0, reset_asserted=bool(reset),
                iost=hex(iost), dma64_bit=bool(iost & 0x1000), bist_error=bool(iost & 0x4000),
                all_zero=not (reset or iost), wrapper_loads=8, total_loads=20,
                mmio_writes=0, selector_writes=0, attach=False)


def verify(folder):
    evidence = pro112_fence.verify(folder)
    sample = receipt((folder/"boot.log").read_text(), False)
    require(sample == receipt((folder/"exit.log").read_text(), True), "D11 exit mismatch")
    evidence["d11state"] = sample
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
