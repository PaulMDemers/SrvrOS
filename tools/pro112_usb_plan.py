"""Verify the private Pro11,2 xHCI allocation and unpublished translation image."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_peer_hold import BLOCKED, USB_READY, MARKERS as HOLD_MARKERS
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbplan:"
MARKERS = (*HOLD_MARKERS, PREFIX)
RECEIPT = re.compile(r"pro112-usbplan: phase=0 rid=160 pinned=128 pages=([1-9][0-9]{1,2}) "
                     r"retained=\1 tables=(9|10|11) levels=4 irq=0 published=0 grant=0")
STORAGE = "xhci: storage slot=2 vendor=0x00000000000013fe product=0x0000000000006700 stage=storage-ready"
DISK = "pro112-logdisk:"
READY = DISK + " port=5 slot=1 ready=1"
DIRECT_STORAGE = STORAGE.replace("slot=2", "slot=1")


# The device dump after the initial plan repeats the storage prefix. It
# reports the disk and its endpoints, whereas discovery reports VID/PID.
DISK_STATUS = re.compile(
    r"xhci: storage slot=1 stage=storage-ready disk=usb0 out=4 in=3 packet=512/512 burst=0/0 "
    r"commands=[1-9][0-9]{0,9} errors=0 offline=0 wait_calls=0 wait_us=0")
DEVICE_STATUS = re.compile(
    r"xhci: device slot=1 port=5 parent=0 hub_port=0 route=0x0000000000000000 slot_type=0 "
    r"addressed=1 configured=1 class=0x[0-9a-f]{16}(/0x[0-9a-f]{16}){2} "
    r"iface=0x[0-9a-f]{16}(/0x[0-9a-f]{16}){2} vendor=0x00000000000013fe product=0x0000000000006700 "
    r"keyboard=0 mouse=0 absolute=0 dci=0 control=[1-9][0-9]{0,9} intr=0 reports=0 mouse_reports=0")


def direct_workspace(boot, final):
    if DISK not in boot and DISK not in final:
        return False
    previous = None
    for log in (boot, final):
        rows = [s for s in log.splitlines() if DISK in s or "xhci: storage " in s or "xhci: device " in s]
        require(len(rows) == 4 and rows[:2] == [DIRECT_STORAGE, READY] and
                DISK_STATUS.fullmatch(rows[2]) and DEVICE_STATUS.fullmatch(rows[3]),
                "wrong workspace disk or unexpected device dump")
        require(previous is None or previous == rows, "workspace disk dump changed")
        previous = rows
        require(not any(s in log for s in ("xhci: hub ", "xhci: hid ", "xhci: slot=",
                                           "usb-hotplug:", "usb-hub:",
                                           "pro112-usbhid:")), "unexpected USB device activity")
    return True


def receipts(boot, final):
    direct = direct_workspace(boot, final)
    first = [line for line in boot.splitlines() if PREFIX in line]
    require(len(first) == 1, "missing or repeated USB plan")
    match = RECEIPT.fullmatch(first[0])
    require(match and 28 <= int(match[1]) <= 128, "invalid USB plan")
    require(not direct or int(match[1]) == 28, "wrong direct workspace extent")
    discovery = [DIRECT_STORAGE, READY] if direct else [STORAGE]
    last = first[0].replace("phase=0", "phase=1")
    require([line for line in final.splitlines() if PREFIX in line] == [*first, last],
            "changed, refused or missing USB plan")
    for is_exit, log in enumerate((boot, final)):
        anchors = ["xhci: firmware handoff=OS-owned", "xhci: scratchpads allocated=16 array=",
                   *discovery, USB_READY, first[0]]
        if direct:
            anchors += ["xhci: storage slot=1 stage=", "xhci: device slot=1 "]
        anchors += [BLOCKED, "workspace-log: snapshot=boot.log "]
        if is_exit:
            anchors += ["workspace-log: durable snapshot=boot.log ", "hsw-sample-ref:", last,
                        "pro112-route: phase=3 ", "pro112-fence-end:"]
        previous = -1
        for anchor in anchors:
            hits = [i for i, line in enumerate(log.splitlines()) if line.startswith(anchor)]
            require(len(hits) == 1 and hits[0] > previous, "misplaced USB checkpoint " + anchor)
            previous = hits[0]
    result = dict(requester="0000:00:14.0", pinned_pages=128, retained_pages=int(match[1]),
                  image_pages=int(match[2]), levels=4, interrupt_entries=0, published=False,
                  dma_granted=False, hardware_isolation_proven=False)
    if direct:
        result["direct_workspace"] = True
    return result


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
