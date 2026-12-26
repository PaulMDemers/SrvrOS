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
FAST = DISK + " port=17 slot=1 ready=1"
LINK = "pro112-link:"
LINK_ROW = re.compile(LINK+r" phase=([0-4]) us=([1-9][0-9]{0,19})" +
                      "".join(f" {k}=0x00000000([0-9a-f]{{8}})" for k in ("cmd","sts","p5","p17")))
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


FAST_STATUS = re.compile(DISK_STATUS.pattern.replace("512/512 burst=0/0", "1024/1024 burst=3/3"))
FAST_DEVICE = re.compile(DEVICE_STATUS.pattern.replace("port=5 ", "port=17 "))


def link_samples(boot, final, ready):
    def extract(log):
        lines = log.splitlines()
        rows = [s for s in lines if LINK in s]
        start = lines.index(ready)
        require(len(rows) == 5 and start >= 6 and lines[start-6:start] == [DIRECT_STORAGE, *rows],
                "missing or misplaced link samples")
        return rows

    rows = extract(boot)
    require(rows == extract(final), "changed link samples")
    samples = []
    for phase, row in enumerate(rows):
        match = LINK_ROW.fullmatch(row)
        require(match and int(match[1]) == phase, "invalid link sample")
        us = int(match[2])
        cmd, sts, hs, ss = (int(word, 16) for word in match.groups()[2:])
        require(us < 1 << 64 and (not samples or us >= samples[-1]["us"]), "link clock")
        if cmd == 0xffffffff or cmd & 2 or sts & 0x800:
            require(hs == ss == 0xffffffff, "port reads while controller unavailable")
        active = None if 0xffffffff in (hs, ss) else [p for p,v in ((5, hs), (17, ss)) if v & 1]
        samples.append(dict(us=us, command=cmd, status=sts, p5=hs, p17=ss, connected=active))
    port = 17 if ready == FAST else 5
    selected = ss if port == 17 else hs
    require(active == [port] and cmd & 1 and not sts & 0x801 and not (hs|ss) & 0x80000010 and
            selected & 0x203 == 0x203 and (selected >> 10) & 15 == (4 if port == 17 else 3)
            and (port == 5 or not selected & 0x1e0), "workspace link not ready")
    return dict(port=port, samples=samples, continuous_link_proven=False)


def direct_workspace(boot, final):
    if DISK not in boot and DISK not in final:
        require(LINK not in boot and LINK not in final, "orphan link samples")
        return False
    previous = None
    for log in (boot, final):
        rows = [s for s in log.splitlines() if DISK in s or "xhci: storage " in s or "xhci: device " in s]
        fast = FAST in rows
        status, device = DISK_STATUS, DEVICE_STATUS
        if fast:
            require(LINK in log, "missing SuperSpeed evidence")
            status, device = FAST_STATUS, FAST_DEVICE
        require(len(rows) == 4 and rows[:2] == [DIRECT_STORAGE, FAST if fast else READY] and
                status.fullmatch(rows[2]) and device.fullmatch(rows[3]),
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
    ready = FAST if FAST in boot.splitlines() else READY
    discovery = [DIRECT_STORAGE, ready] if direct else [STORAGE]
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
        if LINK in boot or LINK in final:
            result["link"] = link_samples(boot, final, ready)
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
