"""Verify the fixed ChipCommon status diagnostic. No shadow or OTP access."""
import json
import re
import sys
from pathlib import Path

import pro112_fence
import pro112_selector as selector
from pro112_binding import require

FIELDS = ("cap", "status", "ext", "pmu", "srom")
ROW = re.compile(r"pro112-ccinfo: pass=([01])" +
                 "".join(f" {k}=0x00000000([0-9a-f]{{8}})" for k in FIELDS) +
                 r" writes=0 board_reads=0")


def receipt(text, final):
    rows = [s for s in text.splitlines() if s.startswith("pro112-ccinfo:")]
    require(len(rows) == 2, "expected two capability passes")
    samples = []
    for i, line in enumerate(rows):
        m = ROW.fullmatch(line)
        require(m and int(m[1]) == i, "invalid capability pass")
        samples.append(tuple(int(v, 16) for v in m.groups()[1:]))
    cap, status, ext, pmu, srom = samples[0]
    require(samples[0] == samples[1] and cap and 0xffffffff not in samples[0], "invalid or unstable")
    local_pmu = bool(cap & 0x10000000 and not ext & 0x40)
    serial = bool(cap & 0x40000000)
    require((local_pmu or not pmu) and (serial or not srom) and not srom & 0x80000000,
            "ungated or busy controller")
    count = 8 + 2 * (local_pmu + serial)
    block = "\n".join([selector.CHIP.replace("loads=2", f"loads={count}"), *rows,
                       selector.CLEAN.replace("loads=2", f"loads={count}")])
    require(block in text, "wrong order or load count")
    normalized = text.replace(block, selector.CHIP + "\n" + selector.CLEAN)
    windows = selector.receipt(normalized, final)
    require(tuple(windows.values()) == ("0x18001000", "0x18101000", "0x0", "0x0", "0x0"),
            "unexpected selector baseline")
    return dict(windows=windows, loads=count, passes=2, cap=hex(cap), status=hex(status),
                ext=hex(ext), pmu=hex(pmu) if local_pmu else None,
                srom=hex(srom) if serial else None, board_reads=0, writes=0, attach=False)


def verify(folder):
    evidence = pro112_fence.verify(folder)
    sample = receipt((folder/"boot.log").read_text(), False)
    require(sample == receipt((folder/"exit.log").read_text(), True), "exit mismatch")
    evidence["ccinfo"] = sample
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
