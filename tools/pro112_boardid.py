"""Replay the gated Pro11,2 shadow ID reads, without accepting an STA identity."""
import json
import re
import sys
from pathlib import Path

import pro112_ccinfo as cc
import pro112_fence
from pro112_binding import require

PROFILE = (0x58680001, 0xa4d, 3, 0x10a22b11, 0x23)
BOARD = re.compile(r"pro112-boardid: ok=1 guards=4 words=10 rev0=0x000000000000([0-9a-f]{4}) "
                   r"rev1=0x000000000000([0-9a-f]{4}) writes=0 attach=0")


def receipt(text, final):
    lines = [line for line in text.splitlines() if line.startswith("pro112-boardid:")]
    require(len(lines) == 1, "missing or duplicate board evidence")
    m = BOARD.fullmatch(lines[0])
    require(m and m[1] == m[2] and m[1] not in ("0000", "ffff"), "failed or unstable board ID")
    clean = cc.selector.CLEAN
    block = lines[0] + "\n" + clean.replace("loads=2", "loads=26")
    require(block in text, "shadow read count or cleanup")
    sample = cc.receipt(text.replace(block, clean.replace("loads=2", "loads=12")), final)
    require(all(sample[k] == hex(v) for k, v in zip(cc.FIELDS, PROFILE)), "unexpected ChipCommon profile")
    return dict(ccinfo=sample, signature="0x0634", format=11, subsystem="106b:0134",
                revision="0x"+m[1], passes=2, shadow_loads=10, controller_guards=4,
                total_loads=26, mmio_writes=0, attach=False, crc_verified=False)


def verify(folder):
    evidence = pro112_fence.verify(folder)
    board = receipt((folder/"boot.log").read_text(), False)
    require(board == receipt((folder/"exit.log").read_text(), True), "board exit mismatch")
    evidence["boardid"] = board
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
