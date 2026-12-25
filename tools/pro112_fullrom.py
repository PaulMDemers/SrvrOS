"""Accept only a fully retired, fenced R11 trial with identical evidence at exit."""
import json
import sys
from pathlib import Path

import pro112_ccinfo as cc
import pro112_fence
from pro112_boardid import PROFILE
from pro112_binding import require

HEADER = "pro112-fullrom: ok=1 verdict=8 guards=4 words=468 passes=2 wiped=1 writes=0 attach=0"


def receipt(text, final):
    lines = [line for line in text.splitlines()
             if line.startswith(("pro112-fullrom", "pro112-shadowid", "pro112-boardid"))]
    require(lines == [HEADER], "failed or ambiguous R11 evidence")
    clean = cc.selector.CLEAN
    block = lines[0] + "\n" + clean.replace("loads=2", "loads=484")
    require(block in text, "shadow read count or cleanup")
    sample = cc.receipt(text.replace(block, clean.replace("loads=2", "loads=12")), final)
    require(all(sample[k] == hex(v) for k, v in zip(cc.FIELDS, PROFILE)), "unexpected ChipCommon profile")
    return dict(ccinfo=sample, words_per_pass=234, passes=2, crc_verified=True,
                identical=True, wiped=True, shadow_subsystem="106b:0112", revision="0x2420",
                total_loads=484, mmio_writes=0, attach=False)


def verify(folder):
    evidence = pro112_fence.verify(folder)
    board = receipt((folder/"boot.log").read_text(), False)
    require(board == receipt((folder/"exit.log").read_text(), True), "board exit mismatch")
    evidence["fullrom"] = board
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
