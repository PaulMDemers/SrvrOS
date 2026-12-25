"""Compare standard PCI evidence at board identification, pre-ECAM and enumeration."""
import json
import re
import sys
from pathlib import Path

import pro112_fence
from pro112_binding import require

FIELDS = ("rp", "link", "command", "device", "ep_link", "final")


def observations(text):
    lines = text.splitlines()
    rows = [(i, line) for i, line in enumerate(lines) if line.startswith("pro112-handoff")]
    require(len(rows) == 2, "missing or repeated handoff")
    def position(prefix):
        found = [i for i, line in enumerate(lines) if line.startswith(prefix)]
        require(len(found) == 1, "missing or repeated boundary " + prefix)
        return found[0]
    require(position("irq: pic masked") < rows[0][0] < position("pmm: frames total=")
            < position("acpi: mcfg allocations=") < rows[1][0]
            < position("ecam-boot-progress: checked PCI window adopted")
            < position("pro112-aer: after=0 bus=0 "), "handoff order")
    result = []
    for phase, (_, line) in enumerate(rows):
        pattern = (f"pro112-handoff: phase={phase} ok=1" +
                   "".join(f" {k}=(0x[0-9a-f]{{16}})" for k in FIELDS) +
                   " cfg_writes=0 attach=0")
        match = re.fullmatch(pattern, line)
        require(match, "missing, failed or malformed handoff")
        values = [int(v, 16) for v in match.groups()]
        require(all(v < 0xffffffff for v in values) and values[1] == 0x70110043, "invalid PCI data")
        result.append(dict(zip(FIELDS, map(hex, values))))
    return result


def verify(folder):
    early, final = [observations((folder / name).read_text()) for name in ("boot.log", "exit.log")]
    require(early == final, "handoff evidence changed")
    evidence = pro112_fence.verify(folder)
    port = evidence["boundaries"]["00:1c.2"]["before"]
    card = evidence["boundaries"]["02:00.0"]["before"]
    reference = dict(rp=port["device"], link=port["link"], command=card["command"],
                     device=card["device"], ep_link=card["link"], final=port["device"])
    evidence["handoff"] = dict(samples=early, pre_scan=reference,
        differences=[[k for k in FIELDS if row[k] != reference[k]] for row in early])
    return evidence


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
