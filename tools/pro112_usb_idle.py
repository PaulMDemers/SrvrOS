"""Verify the private Pro11,2 logger-only window and unpublished revoked image."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_usb_events import MARKERS as EVENT_MARKERS, PREFIX as EVENT
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbidle:"
LOGGER = "pro112-logger: slot=2 hotplug=0 worker=0"
WORKSPACE = "workspace: ready at /work/srvros-work"
MARKERS = (*EVENT_MARKERS, PREFIX, "pro112-logger:")
ENTRY = PREFIX + " phase=0 worker=0 logger=2 pending=0 bells=0"
ROW = re.compile(PREFIX + r" phase=1 worker=0 logger=2 pending=0 bells=([1-9][0-9]{0,9}) "
                 r"in=([1-9][0-9]{0,9}) out=([1-9][0-9]{0,9}) samples=6 begin=([1-9][0-9]{0,18}) "
                 r"end=([1-9][0-9]{0,18}) ticks=([1-9][0-9]{0,9}) revoked_model=1 published=0 released=0")


def receipts(boot, final, report):
    direct = report.get("usb_plan", {}).get("direct_workspace", False)
    logger = LOGGER.replace("slot=2", "slot=1") if direct else LOGGER
    entry = ENTRY.replace("logger=2", "logger=1") if direct else ENTRY
    pattern = re.compile(ROW.pattern.replace("logger=2", "logger=1")) if direct else ROW
    for phase, log in enumerate((boot, final)):
        lines = log.splitlines()
        require([s for s in lines if "pro112-logger:" in s or "usb-hotplug:" in s] == [logger],
                "missing logger reservation or hotplug restarted")
        anchors = [entry, "irq: enabling interrupts", WORKSPACE, logger, "pro112-irqquiet: phase=3 "]
        previous = -1
        for anchor in anchors:
            positions = [i for i, line in enumerate(lines) if line.startswith(anchor)]
            require(len(positions) == 1 and positions[0] > previous, "misplaced USB worker check")
            previous = positions[0]
        indices = [i for i, line in enumerate(lines) if PREFIX in line]
        require(len(indices) == phase+1 and lines[indices[0]] == entry, "missing or mixed idle records")
        for i, index in enumerate(indices):
            require(index+1 < len(lines) and lines[index+1].startswith(f"{EVENT} phase={i} "),
                    "detached idle record")
    m = pattern.fullmatch(lines[indices[1]])
    require(m, "refused or malformed idle interval")
    bells, incoming, outgoing, start, end, ticks = map(int, m.groups())
    window = re.findall(r"^workspace-log: durable snapshot=window\.log monotonic_us=([0-9]+)$", final, re.M)
    irq = report["interrupts"]["checkpoints"]
    require(len(window) == 1 and report["route"]["boot_snapshot_us"] < int(window[0]) < start and
            50000 <= end-start <= 150000 and end <= report["fence"]["checked_us"][3] and
            ticks <= irq[4]["ticks"]-irq[3]["ticks"], "idle clock or checkpoint mismatch")
    events = report["usb_events"]
    delta = events["delta"]
    require(events["outstanding_requests"] == [0, 0] and all(not s["input"] for s in events["snapshots"]),
            "input traffic or outstanding request")
    require(delta["in"] == incoming and delta["out"] == outgoing and
            delta["events"] == delta["bulk"] == incoming+outgoing == bells and
            report["usb_submissions"]["delta"]["transfers"] == bells,
            "non-logger work or unmatched doorbell")
    return dict(begin_us=start, end_us=end, elapsed_us=end-start, ticks=ticks, empty_samples=6,
                logger_doorbells=bells, hotplug_blocked=True, modeled_context_absent=True,
                tables_published=False,
                controller_stopped=False, hardware_drain_proven=False,
                memory_reuse_authorized=False, takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True,
                  irqquiet=True, usbevents=True, usbidle=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
