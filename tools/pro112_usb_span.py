"""Check the Pro11,2 outgoing xHCI addresses against the retained DMA image."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_usb_plan import MARKERS as PLAN_MARKERS, USB_READY, direct_workspace
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbspan:"
MARKERS = (*PLAN_MARKERS, PREFIX)
ARRAY = re.compile(r"xhci: scratchpads allocated=16 array=0x([0-9a-f]{16})")

def submission_row(slots, rings, pages):
    return re.compile(r"pro112-usbspan: phase=([01]) " +
                      f"slots={slots} rings={rings} covered={pages} " +
                      r"commands=([1-9][0-9]{0,2}) "
                      r"transfers=([1-9][0-9]{0,9}) in=([1-9][0-9]{0,9}) out=([1-9][0-9]{0,9}) "
                      r"wraps=(0|[1-9][0-9]{0,9})")


def check_initial_extent(boot, final):
    # A refused extent short-circuits all five dependent USB reports.
    # Surface that earlier failure instead of blaming a missing owner row.
    pattern = r"pro112-usbplan: refused phase=0 pages=([0-9]{1,3}) visited=([0-9]{1,3}) tables=([0-9]{1,2})"
    rows = [line for line in boot.splitlines() if line.startswith("pro112-usbplan:")]
    if len(rows) != 1:
        return
    match = re.fullmatch(pattern, rows[0])
    if match:
        require([line for line in final.splitlines() if line.startswith("pro112-usbplan:")][:1] == rows,
                "changed initial USB refusal")
        pages, visited, tables = map(int, match.groups())
        expected = 28 if direct_workspace(boot, final) else 63
        if pages != expected and pages == visited and 9 <= tables <= 11:
            raise ValueError(f"USB plan refused before logging: {pages} retained pages, expected {expected}")
        raise ValueError("initial USB plan refused")


def submissions(boot, final, plan):
    direct = plan.get("direct_workspace", False)
    slots, rings, pages = (1, 3, 28) if direct else (8, 14, 63)
    pattern = submission_row(slots, rings, pages)
    require(plan["retained_pages"] == pages and plan["pinned_pages"] == 128 and
            not plan["published"] and not plan["dma_granted"], "wrong controller image")
    records = []
    for phase, log in enumerate((boot, final)):
        lines = log.splitlines()
        arrays = [line for line in lines if "xhci: scratchpads allocated=" in line]
        require(len(arrays) == 1 and ARRAY.fullmatch(arrays[0]), "invalid scratchpad address")
        if not phase:
            # The driver allocates the DCBAA first, then the array.
            array = arrays[0]
            base = int(ARRAY.fullmatch(array)[1], 16) - 4096
            last = base + pages*4096 - 1
            require(base % 4096 == 0 and 1 << 24 <= base and base+128*4096 <= 0x7af7a000 and
                    plan["image_pages"] == 9 + ((base >> 21) != (last >> 21)) +
                    ((base >> 30) != (last >> 30)), "USB pool or table extent changed")
        require(arrays[0] == array, "USB pool moved")
        rows = [line for line in lines if PREFIX in line]
        require(len(rows) == phase+1 and rows[:-1] == records, "missing or inconsistent submission count")
        records = rows
        anchors = [USB_READY, rows[0], "pro112-usbplan: phase=0 ", "workspace-log: snapshot=boot.log "]
        if phase:
            anchors += ["workspace-log: durable snapshot=" + name + ".log "
                        for name in ("boot", "ecam", "window")]
            anchors += ["hsw-sample-ref:", rows[1], "pro112-usbplan: phase=1 "]
        previous = -1
        for anchor in anchors:
            hits = [i for i, line in enumerate(lines) if line.startswith(anchor)]
            require(len(hits) == 1 and hits[0] > previous, "misplaced USB submission record")
            previous = hits[0]

    snapshots = []
    for phase, row in enumerate(records):
        match = pattern.fullmatch(row)
        require(match and int(match[1]) == phase, "invalid or refused USB submission record")
        commands, transfers, incoming, outgoing, wraps = map(int, match.groups()[1:])
        require((commands == 4 if direct else 21 <= commands <= 63) and incoming + outgoing <= transfers and
                wraps * 63 <= transfers, "impossible submission totals")
        snapshots.append(dict(commands=commands, transfers=transfers, logger_in=incoming,
                              logger_out=outgoing, wraps=wraps))
    early, late = snapshots
    delta = {k: late[k] - early[k] for k in early}
    require(delta["commands"] == 0 and delta["logger_in"] > 0 and delta["logger_out"] > 0 and
            delta["logger_in"] + delta["logger_out"] <= delta["transfers"] and
            0 <= delta["wraps"] <= delta["transfers"] and late["wraps"] > 0,
            "missing logger traffic, new command or counter regression")
    return dict(slots=slots, rings=rings, covered_pages=pages, above_low_reservation=True,
                snapshots=snapshots, delta=delta, hardware_fetches_proven=False,
                prior_work_drained=False, takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
