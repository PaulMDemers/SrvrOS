"""Verify the fenced PCI primary-window round trip, including exit."""
import json
import sys
from pathlib import Path

import pro112_fence
from pro112_binding import require

ROUND_TRIP = ("pro112-switch: saved=0x0000000018001000 selected=0x000000001810a000 "
              "restored=0x0000000018001000 delayed=0x0000000018001000 writes=2 "
              "target_ok=1 restore_ok=1 ok=1 loads=0 attach=0")
EXIT = "pro112-switch-end: primary=0x0000000018001000 writes=2 ok=1"


def receipt(boot, final):
    fence = pro112_fence.states(boot, final)
    times = fence["checked_us"]
    require(times[3] - times[2] >= 20000, "missing post-restore delay")
    for text, end in ((boot, False), (final, True)):
        lines = [s for s in text.splitlines() if s.startswith(
            ("pro112-fence", "pro112-switch", "pro112-selector", "pro112-cc:", "pro112-barmap"))]
        require(len(lines) == (8 if end else 5) and lines[4] == ROUND_TRIP and
                (not end or lines[6] == EXIT), "missing, changed or misplaced switch evidence")
    return dict(saved="0x18001000", selected="0x1810a000", restored="0x18001000",
                selector_writes=2, verified_through_exit=True, bar_loads=0, attach=False)


def verify(folder):
    result = pro112_fence.verify(folder)
    result["winswitch"] = receipt((folder / "boot.log").read_text(), (folder / "exit.log").read_text())
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
