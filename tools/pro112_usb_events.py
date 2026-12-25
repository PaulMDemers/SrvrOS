"""Reconcile events consumed by the private Pro11,2 USB logger with submissions."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_irq_quiet import MARKERS as IRQ_MARKERS
from pro112_peer import verify
from pro112_usb_span import PREFIX as SUBMITTED
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbevents:"
MARKERS = (*IRQ_MARKERS, PREFIX)
COUNTERS = "events commands ports control data short bulk input in out".split()
PENDING = "hub keyboard pad".split()
ROW = re.compile(PREFIX + r" phase=([01])" +
                 "".join(f" {key}=(0|[1-9][0-9]{{0,9}})" for key in COUNTERS) +
                 "".join(f" {key}=([01])" for key in PENDING))


def receipts(boot, final, submissions):
    snapshots = []
    for phase, log in enumerate((boot, final)):
        lines = log.splitlines()
        indices = [i for i, line in enumerate(lines) if PREFIX in line]
        require(len(indices) == phase+1, "missing or extra USB event record")
        for i, index in enumerate(indices):
            require(index+1 < len(lines) and lines[index+1].startswith(f"{SUBMITTED} phase={i} "),
                    "USB events detached from submission record")
        if phase:
            require(lines[indices[0]] == first, "early event record changed")
        else:
            first = lines[indices[0]]
        m = ROW.fullmatch(lines[indices[-1]])
        require(m and int(m[1]) == phase, "invalid USB event record")
        row = dict(zip(COUNTERS+PENDING, map(int, m.groups()[1:])))
        if submissions.get("slots") == 1:
            require(not any(row[k] for k in ["input", *PENDING]) and row["bulk"] == row["in"]+row["out"],
                    "non-workspace transfer")
        submitted = submissions["snapshots"][phase]
        require(row["commands"] == submitted["commands"] and row["in"] == submitted["logger_in"] and
                row["out"] == submitted["logger_out"] and row["bulk"] >= row["in"]+row["out"] and
                row["short"] <= row["data"] <= row["control"], "unmatched command or transfer")
        require(row["events"] == sum(row[k] for k in ("commands", "ports", "control", "short", "bulk", "input")),
                "inconsistent event count")
        outstanding = 3*row["hub"] + row["keyboard"] + row["pad"]
        require(submitted["transfers"] == 2*row["control"] + row["data"] + row["bulk"] +
                row["input"] + outstanding, "unaccounted transfer entries")
        snapshots.append(row)
    a, b = snapshots
    delta = {k: b[k]-a[k] for k in COUNTERS}
    require(min(delta.values()) >= 0 and delta["commands"] == 0 and
            delta["short"] <= delta["data"] <= delta["control"] and
            delta["bulk"] >= delta["in"]+delta["out"] and min(delta["in"], delta["out"]) > 0,
            "event counters regressed or missing logging completions")
    return dict(snapshots=snapshots, delta=delta, event_ring_entries=64,
                outstanding_requests=[sum(row[k] for k in PENDING) for row in snapshots],
                logger_requests_pending=[0, 0], prior_work_drained=False, controller_stopped=False,
                hardware_fetches_proven=False, memory_reuse_authorized=False, takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True, usbevents=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
