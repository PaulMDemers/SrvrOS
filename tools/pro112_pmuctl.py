"""Check an archived, pre-attach PMU control pair. Never accept capabilities as a reply."""
import json
from pathlib import Path
import re
import sys

import pro112_fence
from pro112_binding import require
from pro112_chipword import check_port, fixed_pair

ROW = re.compile(r"pro112-pmuctl: pass=([01]) bar0=3600 width=4 cap=58680001 ext=3 pmucap=10a22b11 "
                 r"value=0x00000000([0-9a-f]{8}) writes=0 attach=0")


def receipt(text, final):
    pair = fixed_pair(text, final, ROW, 16)
    value = int(pair["value"], 16)
    return dict(pair, bar0="0x3600", no_ilp_on_wait=bool(value & 0x200),
                pll_update=bool(value & 0x400), pmu_capabilities="0x10a22b11")


def verify(folder):
    result = pro112_fence.verify(folder)
    check_port(result)
    sample = receipt((folder / "boot.log").read_text(), False)
    require(sample == receipt((folder / "exit.log").read_text(), True), "PMU control exit mismatch")
    result["pmuctl"] = sample
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
