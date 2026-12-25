"""Verify three private Pro PCI observations bracketing the VT-d and USB work."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import SAMPLED, STATE, verify
from pro112_peer_routes import CARD, IDENTITY, PARENTS, PORT
from pro112_vtd_state import MARKERS as STATE_MARKERS, verify_return

PREFIX = "pro112-census:"
MARKERS = STATE_MARKERS + (PREFIX,)
HEADER = re.compile(r"pro112-census: phase=([0123]) begin=([0-9]+) end=([0-9]+) passes=2 peers=22 writes=0")
ROW = re.compile(r"pro112-census: rid=([0-9]+) id=([0-9]+) buses=([0-9]+) pin=([0-4]) "
                 r"line=([0-9]+) command=([0-9]+) msi=([012]) msix=([012]) pending=([012]),([012])")
BRIDGES = {n for n in IDENTITY if n.startswith(("0000:00:1c.", "0000:06:"))} | {
    "0000:00:01.0", "0000:05:00.0"}
PINS = {"0000:00:00.0": 0, "0000:00:1f.0": 0, PORT: 3,
        "0000:00:1c.3": 4, "0000:00:1f.3": 3}


def devices(lines):
    result = {}
    for name, line in zip(sorted(IDENTITY), lines, strict=True):
        match = ROW.fullmatch(line)
        require(match, "malformed PCI observation")
        rid, identity, buses, pin, irq, cmd, msi, msix, a, b = map(int, match.groups())
        bus = int(name[5:7], 16)
        require(rid == (bus << 8 | int(name[8:10], 16) << 3 | int(name[-1])) and
                identity == int.from_bytes(bytes.fromhex(IDENTITY[name]), "little"), "wrong requester")
        require(pin == PINS.get(name, 1) and irq <= 255 and cmd <= 0x7ff and
                bool(a) == bool(b) and not (msi == msix == 2), "invalid interrupt or command")
        if name in BRIDGES:
            require(buses & 255 == bus and bus < (buses >> 8 & 255) <= buses >> 16 <= 255,
                    "bridge bus range")
        else:
            require(not buses, "endpoint has bridge range")
        result[name] = dict(buses=buses, pin=pin, line=irq, command=cmd, msi=msi, msix=msix,
                            pending=[a, b], master=bool(cmd & 4), intx_disabled=bool(cmd & 1024))
    for name in result:
        bus = name[5:7]
        if bus != "00":
            require((result[PARENTS[bus]]["buses"] >> 8 & 255) == int(bus, 16), "changed parent")
    return result


def sections(log, count):
    anchors = ["pci: devices=23 config=ecam", "pro112-wlan: baseline=complete attach=0 BAR_access=0",
               None, STATE, SAMPLED, None, "xhci: firmware handoff=OS-owned", "irq: enabling interrupts",
               "workspace-log: snapshot=boot.log "]
    if count == 3:
        anchors += ["hsw-sample-ref:", None, "pro112-wlan: saving baseline and returning to Ubuntu",
                    "workspace-log: snapshot=exit.log "]
    return ordered_groups(log, count, anchors)


def ordered_groups(log, count, anchors):
    lines = log.splitlines()
    indices = [i for i, line in enumerate(lines) if PREFIX in line]
    width = 1 + len(IDENTITY)
    require(len(indices) == count * width, "incomplete or extra census")
    last = -1
    groups = []
    for anchor in anchors:
        if anchor is None:
            first = indices[len(groups) * width]
            require(first > last, "misplaced census")
            groups.append(lines[first:first + width])
            last = first + width - 1
        else:
            hits = [i for i, line in enumerate(lines) if line.startswith(anchor)]
            require(len(hits) == 1 and hits[0] > last, "missing or misplaced " + anchor)
            last = hits[0]
    return groups


def snapshot_time(log, name):
    match = re.search(r"^workspace-log: snapshot=" + re.escape(name) + r" monotonic_us=([0-9]+) ", log, re.M)
    require(match, "missing snapshot time")
    return int(match[1])


def decode(boot, final, passes, baseline):
    groups = sections(final, 3)
    require(groups[:2] == sections(boot, 2), "boot and exit census differ")
    saved = snapshot_time(boot, "boot.log")
    require(saved == snapshot_time(final, "boot.log"), "changed boot timestamp")
    phases = observations(groups)
    require(len(passes) == 2 and all(p["retirement_verified"] and p["claim_released"] and
                                    p["target_reads"] == 27 for p in passes) and
            phases[0]["end"] <= passes[0]["begin"] < passes[0]["end"] <= passes[1]["begin"] <
            passes[1]["end"] <= phases[1]["begin"] and phases[1]["end"] <= saved <= phases[2]["begin"]
            and phases[2]["end"] <= snapshot_time(final, "exit.log"), "sample outside census brackets")
    first = phases[0]["devices"]
    for n in (PORT, CARD):
        base = baseline[n[5:]]
        require(first[n]["command"] == int(base["command"], 16) and
                first[n]["msi"] == 1 + base["msi_enabled"], "initial WLAN pair mismatch")
    for phase in phases[1:]:
        for name, row in phase["devices"].items():
            old = first[name]
            require(row["buses"] == old["buses"] and all(bool(row[k]) == bool(old[k])
                    for k in ("msi", "msix")) and bool(row["pending"][0]) == bool(old["pending"][0]),
                    "changed PCI topology or capabilities")
        phase["changed_since_first"] = [n for n in first if first[n] != phase["devices"][n]]
    return dict(phases=phases, continuous_isolation_proven=False, prior_work_drained=False,
                firmware_release_proven=False, writes_authorized=False)


def observations(groups):
    phases = []
    for index, group in enumerate(groups):
        match = HEADER.fullmatch(group[0])
        require(match and int(match[1]) == index, "census order")
        begin, end = map(int, match.groups()[1:])
        require(0 < begin < end <= begin + 100000, "census time bound")
        rows = devices(group[1:])
        phases.append(dict(begin=begin, end=end, devices=rows,
                           masters=[n for n, row in rows.items() if row["master"]],
                           message_enabled=[n for n, row in rows.items() if 2 in (row["msi"], row["msix"])],
                           pending_seen=[n for n, row in rows.items() if 2 in row["pending"]]))
    return phases


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    data = (verify_return(args.folder, args.payloads, census=True) if args.payloads is not None
            else verify(args.folder, sample=True, vtd_state=True, census=True))
    print(json.dumps(data, indent=2))
