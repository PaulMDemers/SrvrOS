"""Require the exact fenced BAR rehearsal in both native snapshots."""
import json
import sys
from pathlib import Path

import pro112_fence
from pro112_binding import require

DONE = ("pro112-barmap: linked=1 verified=1 removed=1 absent=1 frames=3 frees=3 "
        "invlpg=1040 ok=1 loads=0 attach=0")


def receipt(text):
    require([line for line in text.splitlines() if line.startswith("pro112-barmap:")] == [DONE],
            "missing, failed or duplicate BAR transaction")
    start = text.index("pro112-fence: writes=1")
    end = text.find("pro112-fence-state: phase=3")
    require(start < text.index(DONE) < (len(text) if end < 0 else end), "mapping outside fence")


def verify(folder):
    result = pro112_fence.verify(folder)
    for name in ("boot.log", "exit.log"):
        receipt((folder / name).read_text())
    result["barmap"] = dict(pages=[8, 512], verified=True, frames_freed=3,
                            invalidations=1040, aliases_remaining=0, register_loads=0, attach=False)
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
