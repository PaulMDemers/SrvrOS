"""Read-only search for BCM4360 requester evidence. No PCI config or MMIO."""
import argparse
import json
from pathlib import Path
import re
import subprocess

import pro112_aerlog
import pro112_efilog
from pro112_binding import require
from pro112_route_hold import CARD, PORT, MESSAGES, text

MODEL, BOARD = "MacBookPro11,2", "Mac-3CBD00234E554E41"
MARKERS = (f"DMI: Apple Inc. {MODEL}/{BOARD}, BIOS ",
           f"pci {PORT}: [8086:8c14] type 01 class 0x060400 PCIe Root Port",
           f"pci {CARD}: [14e4:43a0] type 00 class 0x028000 PCIe Endpoint",
           f"pci {CARD}: Adding to iommu group 12", MESSAGES[0])
BOOT = "Linux version "
# Include nonmatching machine boots and unparsed candidates in the counts.
# Do not publish IDs, journal text or arbitrary excerpts.
EVENT = r"\bTLP\b|fault addr|\[DMA (Read|Write)|(?:DMAR|IOMMU).*\bfault"
SEARCH = (r"^(Linux version |DMI: |pci 0000:(00:1c\.2|02:00\.0): |DMAR: dmar1: reg_base_addr)"
          rf"|(?i:{EVENT})")
FAULT = re.compile(r"(?:DMAR: )?\[DMA (Read|Write) NO_PASID\] Request device "
                   r"\[(?:0000:)?02:00\.0\] fault addr (0x[0-9a-f]{1,16}) "
                   r"\[fault reason (0x[0-9a-f]{2})\](?: .*)?")
CANDIDATE = re.compile(EVENT, re.I)


def journal(lines):
    boots, records = {}, []
    for line in lines:
        row = json.loads(line)
        require(isinstance(row, dict) and isinstance(row.get("_BOOT_ID"), str) and
                re.fullmatch("[0-9a-f]{32}", row["_BOOT_ID"]) and
                isinstance(row.get("MESSAGE"), str), "invalid kernel journal entry")
        key, message = row["_BOOT_ID"], row["MESSAGE"]
        counts = boots.setdefault(key, [0] * (1 + len(MARKERS)))
        for i, marker in enumerate((BOOT, *MARKERS)):
            matches = message.startswith(marker) if i < 2 else message == marker
            if matches:
                counts[i] += 1
        if CANDIDATE.search(message):
            records.append((key, message))
    matched = {key for key, counts in boots.items() if all(n == 1 for n in counts)}
    require(matched, "no complete MacBookPro11,2 boot profile")
    pages = []
    for key, message in records:
        fault = FAULT.fullmatch(message)
        if key in matched and fault and not int(fault[2], 16) & 4095:
            pages.append(dict(direction=fault[1], page=fault[2], reason=fault[3]))
    return dict(boots_seen=len(boots), matching_boots=len(matched),
                candidate_lines=len(records), requester_fault_pages=pages,
                other_or_unparsed=len(records)-len(pages), exact_address_proven=False)


def profile(root):
    dmi = root/"class/dmi/id"
    card = root/"bus/pci/devices"/CARD
    port = root/"bus/pci/devices"/PORT
    group = card/"iommu_group"
    unit = card/"iommu/intel-iommu"
    core = card/"bcma0:1"
    require(text(dmi/"product_name") == MODEL and text(dmi/"board_name") == BOARD and
            card.resolve(strict=True).parent == port.resolve(strict=True) and
            [text(port/k) for k in ("vendor", "device")] == ["0x8086", "0x8c14"] and
            [text(card/k) for k in ("vendor", "device", "revision", "subsystem_vendor", "subsystem_device")]
            == ["0x14e4", "0x43a0", "0x03", "0x106b", "0x0134"] and
            text(core/"id") == "0x812" and text(core/"rev") == "0x2A", "wrong Pro PCI route or D11")
    require(group.resolve(strict=True).name == "12" and text(group/"type") == "DMA-FQ" and
            [p.resolve(strict=True) for p in (group/"devices").iterdir()] == [card.resolve()] and
            (card/"iommu").resolve(strict=True) == (root/"class/iommu/dmar1").resolve(strict=True) and
            [text(unit/k) for k in ("address", "cap", "ecap")] ==
            ["fed91000", "d2008020660462", "f010da"], "wrong requester group or remapper")
    cap = int(text(unit/"cap"), 16)
    return dict(bridge=(card/"driver").resolve(strict=True).name,
                d11_driver=(core/"driver").resolve(strict=True).name if (core/"driver").is_symlink() else None,
                primary_fault_registers=1+((cap >> 40) & 255),
                fault_offset=hex(((cap >> 24) & 1023)*16))


def ubuntu():
    current = profile(Path("/sys"))
    # -k implies the current boot. Select kernel messages across retained boots.
    data = subprocess.run(["journalctl", "--no-pager", "-q", "_TRANSPORT=kernel", "-o", "json",
                           "--output-fields=MESSAGE", "--grep="+SEARCH],
                          capture_output=True, text=True, timeout=90, check=True)
    require(not data.stderr and current == profile(Path("/sys")), "journal warning or changed profile")
    return dict(current=current, retained=journal(data.stdout.splitlines()))


def archives(folders):
    sessions, samples = set(), []
    for folder in folders:
        require(re.fullmatch(r"session-[0-9a-f]{16}-[0-9]{2}", folder.name) and
                folder.name not in sessions, "invalid or duplicate session")
        sessions.add(folder.name)
        boot = (folder/"boot.log").read_text()
        match = re.search(r"^pro112-efipci: release=0x([0-9a-f]{16}) ", boot, re.M)
        require(match, "missing EFI release")
        verifier = pro112_efilog if "pro112-efilog:" in boot else pro112_aerlog
        result = verifier.verify(folder, match[1])
        if "pre_limine" in result:
            samples.append(result["pre_limine"]["decoded"])
        samples.append(result["decoded"])
    require(samples, "no archived headers")
    return dict(sessions=len(sessions), paired_checkpoints=len(samples),
                card_memory_candidates=sum(s.get("requester") == CARD[5:] and
                                           s.get("packet") in ("MRd", "MWr") for s in samples),
                distinct_decodes=[s for i, s in enumerate(samples) if s not in samples[:i]],
                freshness_proven=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    modes.add_parser("ubuntu")
    modes.add_parser("archives").add_argument("folders", nargs="+", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(ubuntu() if args.mode == "ubuntu" else archives(args.folders), indent=2))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.error(str(error))
