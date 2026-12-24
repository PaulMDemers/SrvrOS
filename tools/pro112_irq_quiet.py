"""Verify private Pro11,2 CPU0 interrupt observations across the USB logging trial."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_usb_span import MARKERS as SPAN_MARKERS
from pro112_vtd_state import inventory_return

PREFIX = "pro112-irqquiet:"
MARKERS = (*SPAN_MARKERS, "pro112-serial:", PREFIX)
ROW = re.compile(r"pro112-irqquiet: phase=([0-4]) pic=65535 vectors=224 passes=2 pending32=([0-3]) "
                 r"ticks=([0-9]+) int80=([0-9]+) other=0 lint=([0-9]+,[0-9]+) "
                 r"tmr=([0-9]+(?:,[0-9]+){6})")


def checkpoints(log, final):
    lines = log.splitlines()
    indices = [i for i, line in enumerate(lines) if PREFIX in line]
    require(len(indices) == (5 if final else 4), "incorrect interrupt checkpoint count")
    anchors = ["pro112-serial: receive_irq=0 route=none", "pci: devices=23 config=ecam",
               "pro112-irqquiet: phase=0 ", "pro112-irqquiet: phase=1 ", "pro112-irqquiet: phase=2 ",
               "irq: enabling interrupts", "pro112-irqquiet: phase=3 ", "workspace-log: snapshot=boot.log "]
    if final:
        anchors += ["pro112-fence-end:", "pro112-irqquiet: phase=4 ", "workspace-log: snapshot=exit.log "]
    require([next(key for key in anchors if line.startswith(key)) for line in lines
             if line.startswith(tuple(anchors))] == anchors, "misplaced interrupt checkpoint")
    require([s for s in lines if "pro112-serial:" in s or "serial: com1 rx irq enabled" in s]
            == [anchors[0]], "unexpected serial interrupt route")
    rows = []
    for phase, index in enumerate(indices):
        m = ROW.fullmatch(lines[index])
        require(m and int(m[1]) == phase, "invalid interrupt checkpoint")
        if phase != 3:
            require(index+1 < len(lines) and lines[index+1].startswith(
                f"pro112-peerhold: phase={min(phase, 3)} "), "detached peer checkpoint")
        ticks, calls = int(m[3]), int(m[4])
        lint, tmr = (list(map(int, field.split(","))) for field in (m[5], m[6]))
        require(all(not (v & ~0x1a7ff) for v in lint) and all(v < 2**32 for v in tmr)
                and not (tmr[0] & 1), "invalid trigger or LINT state")
        require(max(ticks, calls) < 2**64, "counter overflow")
        if rows:
            require(rows[0]["lint"] == lint and rows[0]["tmr"] == tmr and
                    ticks >= rows[-1]["ticks"] + int(phase >= 3) and calls >= rows[-1]["int80"],
                    "changed routing, stalled timer or counter regression")
        rows.append(dict(phase=phase, pending32=int(m[2]), ticks=ticks, int80=calls, lint=lint, tmr=tmr))
    return rows, [lines[i] for i in indices]


def receipts(boot, final):
    _, early = checkpoints(boot, False)
    rows, last = checkpoints(final, True)
    require(early == last[:4], "changed early interrupt receipts")
    return dict(checkpoints=rows, cpu=0, masked_inputs=24, vectors_per_pass=224, passes_per_check=2,
                other_dispatches=0, source_attribution_proven=False, continuous_irq_proven=False,
                takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
