"""Compare saved Pro11,2 PCI inventory and native fence logs. No live PCI access."""
import argparse
import json
from pathlib import Path
import re

import pro112_fence
import pro112_peer
from pro112_binding import require

PORT, CARD = "00:1c.2", "02:00.0"


def inventory(text, snapshot):
    # Restrict flags to this function and capability. DevCtl can also print
    # FLReset-, including on devices advertising FLReset+ in DevCap.
    blocks = {}
    for block in text.strip().split("\n\n"):
        key = block.split()[0]
        require(re.fullmatch(r"[\da-f]{2}:[\da-f]{2}\.[0-7]", key) and key not in blocks,
                "ambiguous lspci inventory")
        blocks[key] = block
    require(PORT in blocks and [k for k in blocks if k.startswith("02:")] == [CARD],
            "unexpected bus 02 topology")
    port, card = blocks[PORT], blocks[CARD]
    require("[8086:8c14] (rev d5)" in port.splitlines()[0] and
            "Bus: primary=00, secondary=02, subordinate=02," in port and
            re.search(r"SltCap:[^\n]* PwrCtrl- ", port), "RP03 route or slot power")
    require("[14e4:43a0] (rev 03)" in card.splitlines()[0] and
            re.search(r"Subsystem:[^\n]*\[106b:0134\]", card), "endpoint identity")
    require(re.findall(r"Capabilities: \[([a-f0-9]{2})\]", card) == ["48", "58", "68", "ac"],
            "unexpected standard capabilities")
    require("[48] Power Management version 3" in card and "Status: D0 NoSoftRst+" in card,
            "PM reset profile")
    cap = re.search(r"\[ac\] Express \(v2\) Endpoint[^\n]*\n\s*DevCap:(.*?)DevCtl:", card, re.S)
    require(cap and re.findall(r"\bFLReset([+-])", cap[1]) == ["-"], "FLR evidence")
    endpoint = snapshot["pci"][CARD]
    require(endpoint["caps"] == {"0x48": "0x1", "0x58": "0x5", "0x68": "0x9", "0xac": "0x10"}
            and endpoint["pmcsr"] == "0x4008", "Ubuntu PM or capability mismatch")
    for key in (PORT, CARD):
        require(re.search(r"DevSta:[^\n]*\bTransPend-(?:\s|$)", blocks[key]) and
                not int(snapshot["pci"][key]["device_status"], 16) & 0x20, "Ubuntu pending")
    return dict(pcie_flr=False, advanced_features=False, d3hot_soft_reset=False,
                slot_power_controller=False, observed_bus_02=[CARD])


def check_isolation_samples(record):
    """Only accept the sampled Pro profile. No inference across sample gaps."""
    port, card = (record["baseline"][key] for key in (PORT, CARD))
    require(port["device_status"] in ("0x10", "0x11") and
            port.get("msi_enabled") is False and card.get("msi_enabled") is False and
            card.get("irq_pin") == 1 and card.get("irq_line") == 0,
            "missing or changed PCI interrupt profile")
    require(card.get("command") == "0x6" and card.get("bus_master") is True and
            record["fence"].get("command_before") == "0x0006" and record["fence"].get("writes") == 1,
            "unexpected inherited bus master or command fence")
    sample = record["sample"]
    passes = sample.get("raw_samples", [])
    require(record.get("unit") == "0xfed91000" and
            isinstance(passes, (tuple, list)) and len(passes) == 2,
            "missing include-all samples")
    # Keep the GSTS diagnosis distinct from CAP, ECAP and RTADDR brackets.
    for rows in passes:
        require(isinstance(rows, (tuple, list)) and len(rows) == 12 and
                all(isinstance(pair, (tuple, list)) and tuple(pair) == (0x1c, 0x41000000)
                    for pair in (rows[0], rows[-1])), "missing or changed include-all GSTS bracket")
    first, second = (pro112_peer.translation(rows)[0] for rows in passes)
    # Compare the saved JSON types too. Numeric zero is not a decoded
    # boolean and must not replace an explicit disabled status.
    require(first == second and json.dumps(first, sort_keys=True) ==
            json.dumps(sample.get("include_all"), sort_keys=True), "inconsistent include-all samples")
    root = int(first["raw"]["RTADDR"], 16)
    require(root and not root & 0xfff, "unexpected inherited pointer profile")
    return root, first["capabilities"]


def summarize(records):
    seen, intervals, exit_gaps, polls = set(), [], [], []
    roots = set()
    profiles = {"0x10": 0, "0x11": 0}
    for r in records:
        session = r["sample"]["session"]
        require(session and session not in seen, "repeated native session")
        seen.add(session)
        fence = r["fence"]
        require(r["dma_isolation"] == "translation_disabled_at_samples" and
                fence["held_until_exit_check"] and fence["command_after"] == "0x0402" and
                not fence["attach"] and not fence["engine_idle_proven"], "unexpected fence")
        for key in (PORT, CARD):
            require(not int(r["baseline"][key]["device_status"], 16) & 0x20,
                    "native pending")
        root, capabilities = check_isolation_samples(r)
        roots.add(root)
        profiles[r["baseline"][PORT]["device_status"]] += 1
        card = r["baseline"][CARD]
        # The Air pool_owned() status gate rejects bit 1 in this profile.
        require(card["device_status"] == "0x12", "endpoint status drift")
        require(card["pmcsr"] == "0x4108" and card["aer_uncorrectable"] == "0x8000" and
                card["aer_correctable"] == "0x2000", "native power or error drift")
        times = fence.get("checked_us")
        pro112_fence.check_times(times)
        intervals.append(times[2] - times[1])
        # The exit check is another observation, not continuous monitoring.
        exit_gaps.append(times[3] - times[2])
        polls.append(fence["polls"])
    require(seen, "missing native sessions")
    # No number of passive receipts can certify prior posted writes, internal
    # work, or a reset epoch. Never synthesize an admission token from them.
    return dict(sessions=len(seen), max_polls=max(polls), rp03_device_status=profiles,
                gsts_brackets=2 * len(seen), interrupt_remapping_enabled_at_samples=False,
                inherited=dict(distinct_root_register_values=len(roots),
                               maximum_guest_address_bits=capabilities["maximum_guest_address_bits"],
                               adjusted_guest_widths=capabilities["known_adjusted_guest_widths"],
                               page_walk_coherent=capabilities["page_walk_coherent"],
                               unsampled_registers=["IRTA", "IQA", "IQH", "IQT", "FSTS"],
                               cold_install_eligible=False, cooperative_handoff_proven=False,
                               prior_work_retired=False),
                endpoint_msi_enabled_at_inventory=False, intx_masked_at_fence_checks=True,
                exclusive_ownership_proven=False, interrupt_isolation_proven=False,
                dma_isolation_proven=False, independent_stall_exit_proven=False,
                hold_us=[min(intervals), max(intervals)], drain_proven=False,
                hold_to_exit_gap_us=[min(exit_gaps), max(exit_gaps)], continuous_fence_proven=False,
                air_status_gate_passes=False, full_reset_proven=False, same_boot_recovery_qualified=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pci_resources", type=Path)
    parser.add_argument("snapshot", type=Path)
    parser.add_argument("sessions", nargs="+", type=Path)
    args = parser.parse_args()
    profile = inventory(args.pci_resources.read_text(), json.loads(args.snapshot.read_text()))
    print(json.dumps(dict(inventory=profile, native=summarize(
        pro112_fence.verify(folder) for folder in args.sessions)), indent=2))
