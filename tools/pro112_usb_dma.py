"""Bind the post-halt xHCI Command check to an independently verified screen."""
import argparse
import json
from pathlib import Path
import re

import pro112_usb_stop as stop
from pro112_binding import require
from pro112_usb_plan import direct_workspace
from pro112_peer import verify
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbdma:"
MARKERS = (*stop.MARKERS, PREFIX)
PLAN = PREFIX + " planned=1 after_halt=1 pages=63 release=0"
DETAIL = re.compile(r"pci_writes=1 checks=6 us=([1-9][0-9]{4,5}) ticks=([1-9][0-9]?) fault=0")
RESULT = "USB Command=2   stable=63   pinned=128   released=0"


HID = "pro112-usbhid:"
HID_ROW = re.compile(HID + r" slot=([45]) hub_port=([12]) keyboard=([01]) mouse=([01]) ep0_only=1")
HUB = "xhci: hub slot=3 root_port=8 ports=3 route=0x0000000000000000 speed=1"


def deferred_inputs(boot, final):
    """Optional children can fail descriptor reads or stay on endpoint zero."""
    rows = [s for s in boot.splitlines() if HID in s]
    require(rows == [s for s in final.splitlines() if HID in s], "changed HID deferral")
    slots = {}
    for row in rows:
        m = HID_ROW.fullmatch(row)
        require(m, "malformed HID deferral")
        slot, port, keyboard, mouse = map(int, m.groups())
        require(slot == port+3 and slot not in slots and keyboard+mouse == 1, "unexpected HID deferral")
        slots[slot] = "keyboard" if keyboard else "mouse"
    if slots:
        for log in (boot, final):
            lines = log.splitlines()
            anchors = [HUB, *rows, "xhci: hid keyboard slot=7 ", "pro112-usbplan: phase=0 "]
            previous = -1
            for anchor in anchors:
                hits = [i for i, line in enumerate(lines) if line.startswith(anchor)]
                require(len(hits) == 1 and hits[0] > previous, "misplaced HID deferral")
                previous = hits[0]
            for slot in slots:
                require(not any(line.startswith(f"xhci: slot={slot} ") or
                                (line.startswith("xhci: hid ") and f" slot={slot} " in line)
                                for line in lines), "conflicting HID outcome")
    return slots


def plan(boot, final, observation):
    direct = direct_workspace(boot, final)
    require(direct == observation["usb_plan"].get("direct_workspace", False), "changed USB profile")
    expected = PLAN.replace("pages=63", "pages=28") if direct else PLAN
    lines = final.splitlines()
    require(PREFIX not in boot and [s for s in lines if PREFIX in s] == [expected] and
            lines.index(expected) == lines.index(stop.PLAN)+1, "missing, mixed or refused DMA plan")
    require(observation["usb_stop"]["planned"] is True and
            observation["usb_plan"]["pinned_pages"] == 128 and
            observation["usb_plan"]["retained_pages"] == (28 if direct else 63) and
            not observation["usb_plan"]["published"], "wrong retained USB pool")
    result = dict(planned=True, terminal_result="unobserved", memory_reuse_authorized=False,
                  native_takeover_authorized=False)
    if direct:
        result["direct_workspace"] = True
    deferred = deferred_inputs(boot, final)
    if deferred:
        result["ep0_only"] = deferred
    return result


def witness(observation, text):
    lines = text.removesuffix("\n").split("\n")
    direct = observation["usb_dma"].get("direct_workspace", False)
    expected = RESULT.replace("stable=63", "stable=28") if direct else RESULT
    require(observation["usb_dma"]["planned"] is True and len(lines) == 6 and
            lines[0].startswith("USB DMA PASS   ") and lines[5] == expected, "incomplete USB DMA screen")
    # Reuse the earlier halt checks, including the exact session and final transfer delta.
    lines[0] = lines[0].replace("USB DMA PASS", "USB STOP PASS", 1)
    report = stop.witness(observation, "\n".join(lines[:4]))
    detail = DETAIL.fullmatch(lines[4])
    require(detail, "invalid DMA checks")
    elapsed, ticks = map(int, detail.groups())
    require(50000 <= elapsed <= 150000 and ticks <= elapsed//10000+1, "inconsistent DMA clock")
    report["usb_dma"] = dict(command_before=6, command_after=2, pci_writes=1, checks=6,
                             elapsed_us=elapsed, ticks=ticks, stable_pages=28 if direct else 63,
                             bus_master_enabled=False, posted_writes_drained=False,
                             independent_containment_proven=False)
    return report


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True,
                  usbevents=True, usbidle=True, usbowner=True, usbstop=True, usbdma=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path, help="six result lines transcribed from the matching photo")
    args = parser.parse_args()
    if args.screen and not args.payloads:
        parser.error("--screen requires a complete verified return with --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
