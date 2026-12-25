"""Match EFI PCI I/O users with the fenced Pro11,2 hardware observations."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_usb_plan import DISK
import pro112_efipci
import pro112_fwmap as fw
from pro112_peer_routes import CARD, PORT, SMBUS, USB, SATA
from pro112_recovery_paths import RP05
from pro112_vtd_state import inventory_return

PREFIX = "pro112-eficlients:"
LEGACY_MARKERS = (*fw.MARKERS, PREFIX, "pro112-efipci:")
LINKS = "pro112-efilinks:"
MARKERS = (*LEGACY_MARKERS, LINKS)
DISK_MARKERS = (*MARKERS, DISK)
CHILD = "pro112-efichild:"
CHILD_MARKERS = (*DISK_MARKERS, CHILD)
CLASSES = ("DevicePath", "SimpleNetwork", "ManagedNetwork", "ManagedNetworkServiceBinding",
           "BlockIo", "SimpleFileSystem", "SimpleTextInput", "SimpleTextOutput")
CHILD_ROW = re.compile(CHILD + r" protocols=([0-9]{1,2}) known=([0-9]{1,3}) entries=([0-9]{1,3}) "
                       r"opens=([0-9]{1,10}) modes=([0-9]{1,2}) managing=([0-9]{1,3}) "
                       r"other=([0-9]{1,3}) targets=([0-9]{1,2})")
LINK_ROW = re.compile(LINKS + r" drivers=([0-9]{1,3}) children=([0-9]{1,3}) linked=([0-9]{1,3}) "
                      r"pci_children=([0-9]{1,3}) shared=([0-9]{1,3}) targets=([0-9]{1,2})")
TARGETS = (CARD, PORT, SMBUS, USB, SATA, RP05)
HEADER = re.compile(PREFIX + r" release=0x([0-9a-f]{16}) checked=([0-9]{1,3}) closed=([0-9]{1,3}) "
                    r"iommu=([0-9]{1,3}) watchdog=([0-9]{1,3})(?: links=1(?: child=1)?)? authority=none")
ROW = re.compile(PREFIX + r" rid=([0-9]{1,5}) present=([01]) entries=([0-9]{1,3}) "
                 r"opens=([0-9]{1,10}) modes=([0-9]{1,2})")


def extract(log):
    lines = log.splitlines()
    indices = [i for i, line in enumerate(lines) if any(k in line for k in (PREFIX, LINKS, CHILD, "pro112-efipci:"))]
    require(len(indices) in (8, 9, 10) and indices[-1]-indices[0] == len(indices)-1, "incomplete or split EFI client inventory")
    return [lines[i] for i in indices]


def relations(line, devices, checked):
    match = LINK_ROW.fullmatch(line)
    require(match, "malformed EFI agent relationships")
    drivers, children, linked, pci_children, shared, targets = map(int, match.groups())
    card = devices[CARD]
    eligible = sum(1 << i for i, key in enumerate(TARGETS) if i and devices[key]["modes"] & 56)
    unnamed = checked - sum(row["present"] for row in devices.values())
    incidental = (card["modes"] & 7).bit_count() + int(card["exclusive"] and not drivers)
    require(bool(drivers) == card["driver"] and bool(children) == card["child"] and
            drivers + children + incidental <= card["entries"] and
            linked <= children and (not linked or drivers) and pci_children <= children and
            (not pci_children or checked > 1) and (not shared or card["modes"] & 56) and
            not targets & ~eligible and targets.bit_count() <= shared <= targets.bit_count() + unnamed,
            "inconsistent EFI agent relationships")
    peers = [key for i, key in enumerate(TARGETS) if targets & (1 << i)]
    return dict(driver_entries=drivers, child_entries=children, children_with_driver_agent=linked,
                pci_child_entries=pci_children, shared_pci_functions=shared, shared_targets=peers,
                other_shared_functions=shared-len(peers), disconnect_authorized=False)


def child_report(line, devices, links):
    match = CHILD_ROW.fullmatch(line)
    require(match, "missing or malformed child protocol report")
    protocols, known, entries, opens, modes, managing, other, targets = map(int, match.groups())
    native = devices[CARD]["present"] and devices[PORT]["present"]
    require(bool(protocols) == native and protocols <= 64 and known < 1 << len(CLASSES) and
            known.bit_count() <= protocols and entries <= min(256, 128*protocols) and
            entries <= opens < 1 << 32 and modes < 64 and bool(entries) == bool(opens) == bool(modes),
            "invalid child protocol counts")
    require(not native or (links["child_entries"] == links["children_with_driver_agent"] == 1 and
                           not links["pci_child_entries"]), "unexpected WLAN child")
    eligible = sum(1 << i for i, key in enumerate(TARGETS) if devices[key]["modes"] & 56)
    parent = sum(1 << i for i, key in enumerate(TARGETS) if key == CARD or key in links["shared_targets"])
    require(other <= managing <= entries and bool(managing) == bool(modes & 56) and
            (modes & 56).bit_count() - int(modes & 48 == 48) <= managing and
            bool(modes & 7) == (entries > managing) and (modes & 7).bit_count() <= entries-managing and
            not targets & ~eligible and (not targets or managing) and (other == managing or targets & 1) and
            (other or not targets & ~parent), "inconsistent child management agents")
    return dict(protocols=protocols, classes=[k for i, k in enumerate(CLASSES) if known & (1 << i)],
                unclassified=protocols-known.bit_count(), entries=entries, opens=opens, modes=modes,
                management_entries=managing, other_agent_entries=other,
                shared_targets=[k for i, k in enumerate(TARGETS) if targets & (1 << i)],
                disconnect_authorized=False)


def inventory(rows):
    header = HEADER.fullmatch(rows[0])
    require(header and rows[-1].startswith("pro112-efipci: release=0x"+header[1]+" "), "EFI image mismatch")
    require((" links=1 " in rows[0]) == (len(rows) >= 9), "missing or unexpected EFI links")
    require((" child=1 " in rows[0]) == (len(rows) == 10), "missing or unexpected EFI child report")
    checked, closed, iommu, watchdog = map(int, header.groups()[1:])
    require(0 < checked == closed <= 128 and max(iommu, watchdog) <= 128, "unclosed EFI references")
    devices = {}
    for name, line in zip(TARGETS, rows[1:7], strict=True):
        m = ROW.fullmatch(line)
        require(m, "invalid PCI I/O client row")
        rid, present, entries, opens, modes = map(int, m.groups())
        bus, dev, fn = (int(v, 16) for v in re.split('[:.]', name)[1:])
        require(rid == (bus << 8 | dev << 3 | fn) and entries <= 128*present and
                entries <= opens < 1 << 32 and modes < 64 and
                bool(entries) == bool(opens) == bool(modes) and
                modes.bit_count() - int(modes & 48 == 48) <= entries, "inconsistent PCI I/O clients")
        devices[name] = dict(present=bool(present), entries=entries, opens=opens, modes=modes,
                             driver=bool(modes & 16), child=bool(modes & 8), exclusive=bool(modes & 32))
    require(sum(v["present"] for v in devices.values()) <= checked and
            sum(v["entries"] for v in devices.values()) <= 512, "excess EFI clients")
    result = dict(release=header[1], checked=checked, own_references_closed=closed,
                  iommu_handles=iommu, watchdog_handles=watchdog, devices=devices,
                  firmware_release_proven=False, continuous_dma_proven=False, continuous_irq_proven=False,
                  independent_recovery_proven=False, native_takeover_authorized=False)
    if len(rows) >= 9:
        result["relationships"] = relations(rows[7], devices, checked)
    if len(rows) == 10:
        result["child"] = child_report(rows[8], devices, result["relationships"])
    return result


def vm(log, release, *, legacy=False):
    pro112_efipci.vm(log, release)
    report = inventory(extract(log))
    require(("relationships" in report) != legacy, "wrong EFI agent profile")
    require(report["release"] == release and not all(report["devices"][k]["present"] for k in (PORT, CARD))
            and DISK not in log and fw.PREFIX not in log and "pro112-fence:" not in log, "unexpected Mac route on VM")
    return report


def receipts(boot, final, observation):
    rows = extract(boot)
    require(rows == extract(final), "changed EFI client record")
    report = inventory(rows)
    require(all(report["devices"][k]["present"] for k in (PORT, CARD)), "missing EFI WLAN route")
    for log in (boot, final):
        require(0 <= log.find(rows[-1]) < log.find(fw.PREFIX+" phase=0 "), "late EFI import")
    pci = pro112_efipci.parse(boot, report["release"], clients=True)
    rp = observation["boundaries"]["00:1c.2"]["before"]
    card = observation["boundaries"]["02:00.0"]["before"]
    require(pci == dict(rp=rp["device"], final=rp["device"], link=rp["link"], command=card["command"],
                        device=card["device"], ep_link=card["link"], header=card["header"],
                        ue=card["ue"], ce=card["ce"]), "EFI and pre-fence PCI observations differ")
    report["pci"] = pci
    report["missing_handles"] = [k for k, v in report["devices"].items() if not v["present"]]
    report["driver_or_child_or_exclusive"] = [k for k, v in report["devices"].items() if v["modes"] & 56]
    return report


def session(folder):
    return fw.session(folder, eficlients=True)


def verify_return(root, archive):
    run = json.loads((root / "run.json").read_text())
    legacy = run.get("expected_receipts") == list(LEGACY_MARKERS)
    markers = next((m for m in (LEGACY_MARKERS, MARKERS, DISK_MARKERS, CHILD_MARKERS)
                    if run.get("expected_receipts") == list(m)), None)
    require(markers is not None, "unknown EFI client profile")
    direct = markers in (DISK_MARKERS, CHILD_MARKERS)
    result = inventory_return(root, archive, markers, session)
    require(result["observation"].get("usb_plan", {}).get("direct_workspace", False) == direct,
            "wrong workspace profile")
    require(("relationships" in result["observation"]["efi_clients"]) != legacy, "wrong EFI agent profile")
    require(("child" in result["observation"]["efi_clients"]) == (markers == CHILD_MARKERS),
            "wrong EFI child profile")
    require(result["observation"]["efi_clients"]["release"] == run["release"], "wrong EFI release")
    manifest = json.loads((archive / run["release"] / "manifest.json").read_text())
    require("loader/P112PCI.EFI" in manifest["sha256"], "missing EFI observer")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path)
    args = parser.parse_args()
    if args.screen and not args.payloads:
        parser.error("--screen requires --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = fw.witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
