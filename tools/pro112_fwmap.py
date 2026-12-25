"""Verify the Pro11,2 EFI map and boot CPU SMI observations. No ownership grant."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
import pro112_drain_check as drain
from pro112_peer import verify
import pro112_usb_dma as dma
from pro112_peer_routes import CARD
from pro112_vtd_state import inventory_return

PREFIX = "pro112-fwmap:"
MARKERS = (*drain.MARKERS, PREFIX)
SAMPLE = re.compile(PREFIX + r" phase=([0-4]) cpu=([0-9]{1,3}) smi=([0-9]{1,10}) us=([0-9]{1,20})")
HEADER = re.compile(PREFIX + r" exited=1 crc=0x00000000([0-9a-f]{8}) count=([0-9]{1,4}) "
                    r"stride=([0-9]{2,3}) authority=none")
PAGE = re.compile(PREFIX + r" page=0x([0-9a-f]{16}) start=0x([0-9a-f]{16}) pages=([0-9]{1,20}) "
                  r"kind=([0-9]{1,10}) attrs=0x([0-9a-f]{16})")


def descriptors(rows):
    header = HEADER.fullmatch(rows[0])
    require(header, "missing EFI exit observation")
    count, stride = map(int, header.groups()[1:])
    require(0 < count <= 4096 and 40 <= stride <= 256 and not stride % 8, "EFI descriptor layout")
    pages = []
    for expected, row in zip((0x7af7a000, 0x7af7b000), rows[1:], strict=True):
        m = PAGE.fullmatch(row)
        require(m, "missing EFI table page")
        page, start, size, kind, attrs = int(m[1], 16), int(m[2], 16), int(m[3]), int(m[4]), int(m[5], 16)
        end = start + size * 4096
        require(page == expected and start % 4096 == 0 and start <= page < end < 1 << 64 and
                kind < 1 << 32, "wrong EFI page coverage")
        pages.append(dict(start=start, end=end, kind=kind, attributes=hex(attrs), runtime=bool(attrs >> 63)))
    require(pages[0] == pages[1] or (count >= 2 and pages[0]["end"] <= pages[1]["start"]),
            "conflicting EFI descriptors")
    return dict(system_table_crc=header[1], descriptors=count, stride=stride, irta=pages[0], root=pages[1])


def isolation_gaps(observation):
    """Bound the intervals between checks, never extrapolating a sampled GSTS."""
    frames = observation["sample"]["raw_samples"]
    slots = observation["sample"]["passes"]
    require(len(frames) == len(slots) == 2 and
            all(list(frame[0]) == list(frame[-1]) == [28, 0x41000000] for frame in frames),
            "different include-all remapper status")
    pre, post = slots
    first, _, held, last = observation["fence"]["checked_us"]
    check = observation["drain_check"]
    before, after = check["begin_us"], check["end_us"]
    require(pre["slot_begin"] < pre["slot_end"] <= post["slot_begin"] < post["slot_end"] <=
            first < held <= before < after < last, "unordered VT-d checks")
    phases = observation["census"]["phases"]
    require([CARD in p["masters"] for p in phases] == [True, True, False, False],
            "unexpected WLAN bus-master state")
    return dict(pre_fence_status_reads=4, translation_enabled_at_samples=False,
                interrupt_remapping_enabled_at_samples=False,
                between_pre_fence_windows_us=post["slot_begin"]-pre["slot_end"],
                between_pre_and_post_fence_windows_us=before-post["slot_end"],
                after_inventory_to_exit_check_us=last-after,
                dma_retirement_proven=False, continuous_remapping_excluded=True)


def receipts(boot, final, observation):
    def extract(log, last):
        lines = log.splitlines()
        indices = [i for i, line in enumerate(lines) if PREFIX in line]
        require(len(indices) == (11 if last else 7), "missing or refused firmware sample")
        for pos in ([0, 7] if last else [0]):
            require(indices[pos+3] == indices[pos]+3, "split firmware inventory")
        anchors = ["pro112-census: phase=0 ", "pro112-census: phase=1 ", "pro112-fence-state: phase=0 ",
                   "pro112-draincheck: ok=1 ", "xhci: firmware handoff=", "pro112-usbowner: stage=2 "]
        if last:
            anchors += ["pro112-usbowner: stage=3 ", "pro112-usbdma: planned=1 "]
        positions = []
        for anchor in anchors:
            hits = [i for i, line in enumerate(lines) if line.startswith(anchor)]
            require(len(hits) == 1, "missing or repeated firmware checkpoint")
            positions.append(hits[0])
        require(indices[3] < positions[0] < positions[1] < indices[4] < positions[2] <
                positions[3] < indices[5] < positions[4] < positions[5] < indices[6] and
                (not last or indices[6] < positions[6] < positions[7] < indices[7]), "misplaced firmware sample")
        return [lines[i] for i in indices]

    rows = extract(final, True)
    require(extract(boot, False) == rows[:7] and rows[1:4] == rows[8:], "changed EFI observations")
    # The first physical image emitted phase zero before boot_status
    # finished its line. Compare the original rows across both logs first.
    rows[0] = rows[0].removeprefix("Pro11,2: checking large PCI configuration pages before enumeration")
    info = descriptors(rows[1:4])
    series = []
    for phase, row in enumerate([rows[0], *rows[4:8]]):
        m = SAMPLE.fullmatch(row)
        require(m and int(m[1]) == phase and int(m[2]) < 256 and int(m[3]) < 1 << 32 and
                0 < int(m[4]) < 1 << 64, "wrong firmware phase or counter")
        series.append(dict(cpu=int(m[2]), smi=int(m[3]), us=int(m[4])))
    require({s["cpu"] for s in series} == {observation["interrupts"]["cpu"]}, "changed CPU")
    a, b, c, d, e = [s["us"] for s in series]
    census = observation["census"]["phases"]
    usb = observation["usb_owner"]["samples"]
    require(a <= census[0]["begin"] < census[1]["end"] <= b <= observation["fence"]["checked_us"][0] <
            observation["drain_check"]["end_us"] <= c <= usb[0]["us"] < usb[2]["us"] <= d <=
            usb[3]["us"] < census[3]["end"] <= e, "firmware clock outside checkpoints")
    deltas = [(y["smi"] - x["smi"]) % (1 << 32) for x, y in zip(series, series[1:])]
    return dict(**info, isolation=isolation_gaps(observation), boot_services_exited=True, samples=series, smi_deltas_mod32=deltas,
                smi_counter_changed=any(deltas), firmware_exclusion_proven=False,
                continuous_dma_proven=False, continuous_irq_proven=False,
                independent_recovery_proven=False, native_takeover_authorized=False)


def witness(observation, text):
    lines = text.removesuffix("\n").split("\n")
    require(len(lines) == 7, "expected USB DMA and terminal EFI observations")
    screen = dma.witness(observation, "\n".join(lines[:6]))
    match = re.fullmatch(r"EFI exit=1 cpu=([0-9]{1,3}) smi=([0-9]{1,10}) delta=([0-9]{1,10}) us=([0-9]{1,20})",
                         lines[6])
    require(match, "missing terminal EFI observation")
    cpu, count, delta, us = map(int, match.groups())
    last = observation["firmware_map"]["samples"][-1]
    require(cpu == last["cpu"] and count < 1 << 32 and delta == (count - last["smi"]) % (1 << 32)
            and last["us"] + screen["elapsed_us"] + screen["usb_dma"]["elapsed_us"] <= us < 1 << 64,
            "terminal EFI and log disagree")
    screen["terminal_smi"] = dict(cpu=cpu, smi=count, delta_mod32=delta, us=us,
                                  since_last_log_us=us-last["us"], firmware_exclusion_proven=False)
    return screen


def session(folder, **options):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True,
                  usbevents=True, usbidle=True, usbowner=True, usbstop=True, usbdma=True, draincheck=True, fwmap=True, **options)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path, help="seven lines from the matching USB DMA and EFI photo")
    args = parser.parse_args()
    if args.screen and not args.payloads:
        parser.error("--screen requires --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
