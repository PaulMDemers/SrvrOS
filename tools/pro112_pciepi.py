"""Verify two fenced PCIe Gen2 shadow word-zero reads and selector handback."""
import json
import re
import sys
from pathlib import Path

import pro112_fence
import pro112_selector
import pro112_winswitch
from pro112_binding import require

ROW = re.compile(r"pro112-pciepi: offset=2048 width=2 loads=2 match=1 "
                 r"a=0x000000000000([0-9a-f]{4}) b=0x000000000000([0-9a-f]{4}) writes=0 attach=0")
SWITCH = pro112_winswitch.ROUND_TRIP.replace("1810a000", "18003000").replace("loads=0", "loads=2")


def receipt(boot, final):
    times = pro112_fence.states(boot, final)["checked_us"]
    require(times[3]-times[2] >= 20000, "missing delayed selector check")

    def rows(text):
        return [s for s in text.splitlines() if s.startswith(
            ("pro112-fence", "pro112-switch", "pro112-selector", "pro112-cc:", "pro112-barmap",
             "pro112-erom", "pro112-pciepi", "pro112-shadowid"))]

    lines, full = rows(boot), rows(final)
    require(len(lines) == 8 and len(full) == 11 and full[:-3] == lines and
            full[-2] == pro112_winswitch.EXIT and lines[4] == pro112_selector.CHIP and
            lines[5] == pro112_selector.CLEAN.replace("loads=2", "loads=4") and
            lines[7] == SWITCH, "snapshot, selector or mapping evidence")
    m = ROW.fullmatch(lines[6])
    require(m and m[1] == m[2] and m[1] != "ffff", "invalid or changing PCIe shadow")
    index = int(m[1], 16) >> 12
    return dict(page="0x18003000", offset="0x800", word="0x"+m[1], index=index,
                matches_model=index == 3, loads=2, mmio_writes=0, selector_writes=2,
                restored=True, attach=False)


def verify(folder):
    result = pro112_fence.verify(folder)
    result["pciepi"] = receipt((folder/"boot.log").read_text(), (folder/"exit.log").read_text())
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
