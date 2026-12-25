"""Bind paired xHCI readbacks to the Pro11,2 boot reset and idle interval."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_peer_hold import USB_READY
from pro112_usb_idle import MARKERS as IDLE_MARKERS, PREFIX as IDLE
from pro112_usb_span import ARRAY
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbowner:"
MARKERS = (*IDLE_MARKERS, PREFIX)
CONTROLLER = ("xhci: bus=0 dev=20 fn=0 vendor=0x0000000000008086 device=0x0000000000008c31 "
              "mmio=0x00000000a0a00000 version=0x0000000000000100 ports=21 slots=32 op=yes")
FIELDS = "offset legacy control command status iman size dcbaa erst erdp".split()
ROW = re.compile(PREFIX + r" stage=([0-8]) us=([1-9][0-9]{0,18}) pairs=1" +
                 "".join(f" {key}=(0|[1-9][0-9]{{0,9}})" for key in FIELDS) + r" writes=0")


def receipts(boot, final, report):
    early = []
    for phase, log in enumerate((boot, final)):
        lines = log.splitlines()
        devices = [s for s in lines if s.startswith("xhci: bus=")]
        require(devices == [CONTROLLER] and lines.index(CONTROLLER) < lines.index(USB_READY),
                "wrong USB controller or mapping")
        rows = [s for s in lines if PREFIX in s]
        require(len(rows) == (9 if phase else 3) and rows[:len(early)] == early,
                "changed or missing owner samples")
        start = lines.index(USB_READY)+1
        require(start+3 < len(lines) and lines[start:start+3] == rows[:3] and lines[start+3].startswith(IDLE+" phase=0 "),
                "detached boot controller check")
        if phase:
            last = lines.index(rows[3])
            require(lines[last:last+6] == rows[3:] and last+6 < len(lines) and
                    lines[last+6].startswith(IDLE+" phase=1 "), "detached idle controller check")
        else:
            early = rows
    pool = [ARRAY.fullmatch(s) for s in lines if "xhci: scratchpads allocated=" in s]
    require(len(pool) == 1 and pool[0], "missing pool reference")
    base = int(pool[0][1], 16)-4096
    idle = report["usb_idle"]
    events = report["usb_events"]["snapshots"]
    samples = []
    for stage, line in enumerate(rows):
        m = ROW.fullmatch(line)
        require(m and int(m[1]) == stage, "malformed or refused controller check")
        r = dict(zip(FIELDS, map(int, m.groups()[2:])))
        require(max(r.values()) < 1 << 32, "controller word overflow")
        r["us"] = int(m[2])
        if stage:
            require(r["us"] >= samples[-1]["us"] + (10000 if stage > 3 else 0) and
                    r["offset"] == samples[0]["offset"] and r["legacy"] == samples[0]["legacy"],
                    "controller time or capability drift")
        require(32 <= r["offset"] <= 65536-8 and not r["offset"] % 4 and
                r["legacy"] & 0x10100ff == 0x1000001 and not r["control"] & 0xe011,
                "legacy handoff mismatch")
        live = stage >= 2
        require(r["command"] & 7 == int(live) and r["status"] & 0x1805 == int(not live),
                "unexpected reset, halt, error or global interrupt")
        # The first two pairs do not sample runtime registers. Zero is a
        # placeholder, never evidence about firmware ring addresses.
        if not live:
            require(not any(r[k] for k in FIELDS[5:]), "unexpected early runtime fields")
        else:
            index = events[int(stage >= 3)]["events"] % 64
            require(r["iman"] in (0, 1) and r["size"] == 1 and r["dcbaa"] == base and
                    r["erst"] == base+20*4096 and r["erdp"] == base+19*4096+16*index,
                    "interrupt enable or ring address mismatch")
        samples.append(r)
    require(report["census"]["phases"][2]["end"] <= samples[0]["us"] and
            samples[2]["us"] < report["route"]["boot_snapshot_us"] and
            idle["begin_us"] <= samples[3]["us"] and samples[8]["us"] <= idle["end_us"],
            "controller checks outside fenced interval")
    return dict(samples=samples, boot_halt_observed=True, ready_after_boot_reset=True,
                primary_interrupt_enabled=False, live_pairs=7, controller_stopped_at_exit=False,
                firmware_release_proven=False, prior_work_drained=False, continuous_isolation_proven=False,
                memory_reuse_authorized=False, takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True,
                  irqquiet=True, usbevents=True, usbidle=True, usbowner=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
