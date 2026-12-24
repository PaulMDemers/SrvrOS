"""Verify the private all-peer hold against the native Pro census and route fence."""
import argparse
import json
from pathlib import Path

from pro112_alias import DONE
from pro112_binding import require
from pro112_census import observations, ordered_groups, snapshot_time
from pro112_fence import states
from pro112_peer import SAMPLED, verify
from pro112_peer_routes import CARD, IDENTITY, TBT
from pro112_return_audit import timing
from pro112_route_hold import receipts
from pro112_vtd_state import inventory_return

MARKERS = ("boot.log", "exit.log", "pro112-ecam:", "pro112-aer-end:", "pro112-peer:",
           "hsw-sample-ref:", "pro112-wlan: baseline=", "pro112-wlan: saving baseline",
           "pro112-census:", "pro112-peerhold:", "pro112-route:", "pro112-fence:", "pro112-fence-end:",
           "pro112-peer-usb:")
USB_READY = "pro112-peer-usb: claims=22 inputs=24 usb_skipped=1 policy=3 client=0"
BLOCKED = "intel-boot-claim: v=1 policy=3 client=0 immutable=1 hardware_ownership=0 managed_pages=0"

# Native 963854d190ffb5e2. Routing ranges include unused buses. Do not
# substitute Linux command words, interrupt numbers or enabled message routes.
BUS_RANGES = {
    "00:01.0": 0x9b0500, "00:1c.0": 0x010100, "00:1c.2": 0x020200,
    "00:1c.3": 0x030300, "00:1c.4": 0x040400, "05:00.0": 0x6b0605,
    "06:00.0": 0x070706, "06:03.0": 0x380806, "06:04.0": 0x393906,
    "06:05.0": 0x6a3a06, "06:06.0": 0x6b6b06,
}
DISABLED = {"00:1c.0", "06:03.0", "06:04.0", "06:05.0", "06:06.0"}
NO_PCIE = {"00:00.0", "00:14.0", "00:16.0", "00:1f.0", "00:1f.3"}
NO_MSI = {"00:00.0", "00:1f.0", "00:1f.3"}


def check_profile(phase, rows):
    require(rows.keys() == IDENTITY.keys(), "missing peer")
    for name, row in rows.items():
        short = name[5:]
        buses = BUS_RANGES.get(short, 0)
        command = 7 if buses or short == "00:1f.0" else 6
        if short in DISABLED:
            command = 0
        elif short == "00:1f.3":
            command = 3
        elif name == CARD and phase >= 2:
            command = 0x402
        require(row["command"] == command and row["buses"] == buses and
                row["line"] == (255 if buses else 0) and row["msi"] == int(short not in NO_MSI) and
                row["msix"] == int(name == TBT) and row["pending"] == [int(short not in NO_PCIE)]*2,
                f"peer drift at {name} phase {phase}")


def groups(log, final, *, irqquiet=False):
    inputs = "masked=24 serial=0" if irqquiet else "masked=23 serial=36"
    count = 4 if final else 3
    marks = [f"pro112-peerhold: phase={i} claims=22 inputs=24 {inputs} usb_skipped={int(i==3)}"
             for i in range(count)]
    require([line for line in log.splitlines() if "pro112-peerhold:" in line] == marks,
            "wrong peer hold receipt")
    require([line for line in log.splitlines() if line.startswith(
        ("pro112-peer-usb:", "pro112-peer-failure:", "intel-boot-claim:", "intel-gfx:"))] ==
        [USB_READY, BLOCKED], "missing USB checkpoint, lost hold or unexpected display client")
    anchors = ["pci: devices=23 config=ecam", "pro112-wlan: baseline=complete attach=0 BAR_access=0",
               marks[0], None, DONE, SAMPLED, marks[1], None, "pro112-fence-state: phase=0 ",
               "pro112-fence: writes=1 ", marks[2], None, "xhci: firmware handoff=OS-owned",
               USB_READY, BLOCKED, "irq: enabling interrupts", "workspace-log: snapshot=boot.log "]
    if final:
        anchors += ["hsw-sample-ref:", "pro112-fence-end:", marks[3], None,
                    "pro112-wlan: saving baseline and returning to Ubuntu", "workspace-log: snapshot=exit.log "]
    return ordered_groups(log, count, anchors)


def check(boot, final, report, *, irqquiet=False):
    require(report["dma_isolation"] == "translation_disabled_at_samples" and
            not any(v["changed"] for v in report["boundaries"].values()), "unexpected preflight")
    for log in (boot, final):
        require(not any(line.startswith(("pro112-selector:", "pro112-barmap:", "pro112-switch:"))
                        for line in log.splitlines()), "mixed peer hold")
    report["fence"] = states(boot, final)
    report["route"] = receipts(boot, final, irqquiet=irqquiet)
    timing(report)
    sections = groups(final, True, irqquiet=irqquiet)
    require(sections[:3] == groups(boot, False, irqquiet=irqquiet), "changed early PCI census")
    phases = observations(sections)
    for i, phase in enumerate(phases):
        check_profile(i, phase["devices"])
    p, q = report["sample"]["passes"]
    t = report["fence"]["checked_us"]
    require(phases[0]["end"] <= p["begin"] and q["end"] <= phases[1]["begin"] and
            phases[1]["end"] <= t[0] and t[2] <= phases[2]["begin"] and
            phases[2]["end"] <= report["route"]["boot_snapshot_us"] and
            t[3] <= phases[3]["begin"] and phases[3]["end"] <= snapshot_time(final, "exit.log"),
            "invalid peer hold timing")
    report["census"] = dict(phases=phases, functions=22, held_inputs=24, serial_vector=None if irqquiet else 36,
                            unavailable_pending=sorted(NO_PCIE), software_holds_checked=True,
                            legacy_graphics_blocked=True, post_usb_checked=True,
                            continuous_isolation_proven=False, prior_work_drained=False,
                            firmware_release_proven=False, writes_authorized=False)


def session(folder):
    return verify(folder, sample=True, peerhold=True)


def verify_return(root, archive):
    return inventory_return(root, archive, MARKERS, session)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    args = parser.parse_args()
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    print(json.dumps(result, indent=2))
