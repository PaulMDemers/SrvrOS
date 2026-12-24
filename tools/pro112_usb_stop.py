"""Audit the USB archive separately from the photographed terminal result."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_peer import verify
from pro112_usb_owner import MARKERS as OWNER_MARKERS
from pro112_vtd_state import inventory_return

PREFIX = "pro112-usbstop:"
PAGER = "pro112-usbpf:"
MARKERS = (*OWNER_MARKERS, PAGER, PREFIX)
INIT = re.compile(PAGER + r" ready=1 reads=(0|[1-9][0-9]{0,9}) writes=(0|[1-9][0-9]{0,9}) "
                  r"resolved=(0|[1-9][0-9]{0,9}) returned=(0|[1-9][0-9]{0,9}) failed=0")
PLAN = PREFIX + " planned=1 after_unmount=1 witness=screen"
SCREEN = re.compile(
    r"USB STOP PASS   (session-[0-9a-f]{16}-[0-9a-f]{2})\n"
    r"events=([1-9][0-9]{0,9}) bells=([1-9][0-9]{0,9}) writes=3 fault=0\n"
    r"samples=6 elapsed_us=([1-9][0-9]{4,5}) ticks=([1-9][0-9]{0,8})\n"
    r"Halted   EINT=0   IP=0   IE=0   PCI and IRQ holds retained\n?")


def init_receipt(boot, final):
    rows = [line for line in boot.splitlines() if PAGER in line]
    require(len(rows) == 1 and rows == [line for line in final.splitlines() if PAGER in line],
            "missing, repeated or changed pager receipt")
    m = INIT.fullmatch(rows[0])
    require(m, "refused or malformed init observation")
    reads, writes, resolved, returned = map(int, m.groups())
    require(reads+writes == resolved == returned < 2**32, "unmatched user page miss")
    for log in (boot, final):
        require(0 <= log.find("init: readiness=ready ") < log.index(rows[0]) <
                log.find("pro112-irqquiet: phase=3 "), "pager receipt outside init")
    return dict(reads=reads, writes=writes, resolved=resolved, returned=returned)


def plan(boot, final, observation):
    require(PREFIX not in boot and [s for s in final.splitlines() if PREFIX in s] == [PLAN],
            "missing or refused terminal plan")
    require(0 <= final.rfind("pro112-census: rid=") < final.index(PLAN) <
            final.index("pro112-wlan: saving baseline"), "misplaced terminal plan")
    samples = observation["usb_owner"]["samples"]
    require(len(samples) == 9 and all((s["command"], s["status"], s["iman"]) == (1, 24, 1)
                                      for s in samples[2:]), "different running or pending profile")
    return dict(planned=True, init_misses=init_receipt(boot, final), terminal_result="unobserved", native_takeover_authorized=False,
                memory_reuse_authorized=False)


def witness(observation, text):
    """Require a separate transcription. The files end before unmount."""
    require(observation["usb_stop"]["planned"] is True, "no plan")
    match = SCREEN.fullmatch(text)
    require(match and match[1] == observation["sample"]["session"], "wrong or incomplete screen")
    events, bells, elapsed, ticks = map(int, match.groups()[1:])
    old_events = observation["usb_events"]["snapshots"][1]["events"]
    old_bells = observation["usb_idle"]["logger_doorbells"]
    require(events-old_events == bells-old_bells > 0, "missing or unmatched exit transfers")
    require(50000 <= elapsed <= 150000 and ticks <= elapsed//10000+1, "inconsistent terminal clock")
    return dict(source="screen_transcription", session=match[1], events=events, bells=bells,
                final_requests=bells-old_bells, halted=True, primary_pending=False,
                samples=6, elapsed_us=elapsed, ticks=ticks, writes=3,
                prior_work_drained=False, continuous_isolation_proven=False,
                independent_reset_proven=False, memory_reuse_authorized=False, native_takeover_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True, usbplan=True, usbspan=True, irqquiet=True,
                  usbevents=True, usbidle=True, usbowner=True, usbstop=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path, help="four result lines transcribed from a photo")
    args = parser.parse_args()
    if args.screen and not args.payloads:
        parser.error("--screen requires a complete verified return with --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
