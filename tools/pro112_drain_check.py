"""Read-only VT-d command inventory after the WLAN fence, before USB."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
import pro112_usb_dma as dma
from pro112_vtd_state import inventory_return

PREFIX = "pro112-draincheck:"
MARKERS = (*dma.MARKERS, PREFIX)
ROW = re.compile(PREFIX + r" pass=([01]) root=0x000000007af7b000 irta=0x000000007af7a007 "
                 r"ccmd=0x([0-9a-f]{16}) iotlb=0x([0-9a-f]{16}) pmen=0x00000000([0-9a-f]{8})")
END = re.compile(PREFIX + r" ok=1 reads=66 writes=0 retired=1 freed=2 invlpg=2 "
                 r"begin=([1-9][0-9]{0,19}) end=([1-9][0-9]{0,19})")


def receipts(boot, final, observation):
    def extract(log):
        lines = log.splitlines()
        indices = [i for i, line in enumerate(lines) if PREFIX in line]
        require(len(indices) == 3 and indices == list(range(indices[0], indices[0]+3)),
                "missing or mixed drain inventory")
        start = indices[0]
        require(start > 0 and lines[start-1].startswith("pro112-census: rid=1792 ") and
                0 <= log.index("pro112-census: phase=2 ") < log.index(PREFIX) <
                log.index("xhci: firmware handoff="), "outside fenced pre-USB window")
        return lines[start:start+3]

    rows = extract(boot)
    require(rows == extract(final), "changed drain inventory")
    a, b = (ROW.fullmatch(row) for row in rows[:2])
    end = END.fullmatch(rows[2])
    require(a and b and end and a[1] == "0" and b[1] == "1" and a.groups()[1:] == b.groups()[1:],
            "refused, unstable or incomplete register observations")
    begin, finish = map(int, end.groups())
    require(observation["census"]["phases"][2]["end"] <= begin < finish <=
            observation["usb_owner"]["samples"][0]["us"] and finish-begin <= 100000,
            "inconsistent register inventory time")
    sample = observation["sample"]["include_all"]
    require(sample["raw"]["RTADDR"] == "0x000000007af7b000" and
            sample["raw"]["GSTS"] == "0x41000000" and
            observation["fence"]["held_until_exit_check"] is True, "changed remapper or PCI fence")
    ccmd, iotlb, pmen = (int(x, 16) for x in a.groups()[1:])
    require(all(v & 0xffffffff != 0xffffffff and v >> 32 != 0xffffffff
                for v in (ccmd, iotlb, pmen)), "unavailable register")
    # Even an exact match for a global DR+DW acknowledgement here
    # predates any new command and cannot certify a fresh completion.
    return dict(begin_us=begin, end_us=finish, context_command=hex(ccmd), iotlb=hex(iotlb),
                protected_memory_enable=hex(pmen), pending=bool((ccmd | iotlb) >> 63),
                preexisting_global_result=iotlb == 0x1203000000000000,
                matches_test_initial_state=(ccmd in (0, 0x0800000000000000) and
                                            iotlb in (0, 0x0200000000000000) and pmen == 0),
                register_writes=0, drain_completion_observed=False, firmware_exclusion_proven=False,
                register_write_authorized=False, native_takeover_authorized=False)


def describe(observation):
    """Decode a verified inventory without treating inherited bits as a completion."""
    row = observation["drain_check"]
    context, iotlb, pmen = (int(row[name], 16) for name in
                            ("context_command", "iotlb", "protected_memory_enable"))
    first, _, third, last = observation["fence"]["checked_us"]
    begin, end = row["begin_us"], row["end_us"]
    usb = observation["usb_owner"]["samples"][0]["us"]
    require(first < third <= begin < end <= usb < last and row["register_writes"] == 0,
            "expected read-only inventory between fence checks")
    # CIRG/CAIG, IIRG/IAIG and DID are the raw fields. Global invalidation
    # ignores DID. Neither a global result nor retained DR/DW proves timing.
    return dict(context_requested=(context >> 61) & 3, context_actual=(context >> 59) & 3,
                iotlb_requested=(iotlb >> 60) & 3, iotlb_actual=(iotlb >> 57) & 3,
                domain_field=(iotlb >> 32) & 0xffff, read_drain=bool(iotlb & (1 << 49)),
                write_drain=bool(iotlb & (1 << 48)), busy=bool((context | iotlb) >> 63),
                matches_replay_fixture=(context, iotlb, pmen) ==
                (0x2800000000000000, 0x1200000300000000, 0),
                first_fence_to_begin_us=begin-first, duration_us=end-begin,
                end_to_usb_us=usb-end, end_to_exit_check_us=last-end,
                drain_completion_observed=False, register_write_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True,
                  usbevents=True, usbidle=True, usbowner=True, usbstop=True, usbdma=True, draincheck=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path, help="six lines from the matching USB DMA photo")
    args = parser.parse_args()
    if args.screen and not args.payloads:
        parser.error("--screen requires --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = dma.witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
