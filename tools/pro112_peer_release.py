"""Account for unreleased peers across a verified USB plan and two Ubuntu boots.

This is a refusal report. Software claims and Linux driver bindings are
never converted into device release, interrupt retirement or DMA grants.
"""
import argparse
import json
from pathlib import Path

from pro112_binding import require
from pro112_census import BRIDGES, PINS
from pro112_peer_routes import CARD, IDENTITY, PARENTS, PORT, SATA, SMBUS, USB
from pro112_recovery_paths import audit
import pro112_drain_check
import pro112_fwmap
import pro112_eficlients
import pro112_irq_quiet
import pro112_usb_dma
import pro112_usb_events
import pro112_usb_idle
import pro112_usb_owner
import pro112_usb_plan
import pro112_usb_span
import pro112_usb_stop


AUDIO = {"0000:00:03.0", "0000:00:1b.0"}


def ubuntu(snapshot, expected):
    paths = snapshot["paths"]
    evidence = paths["evidence"]
    require(snapshot["boot"] == expected == evidence["returned_boot"] and
            paths["report"] == audit(evidence), "unmatched Ubuntu ownership evidence")
    route = evidence["routes"]
    current = route["first"]
    # Numeric IRQ and group assignments may change across boots. Compare
    # source, hardware index, mode and handler, including unused allocations.
    require(snapshot["headers"].keys() == IDENTITY.keys(), "incomplete Ubuntu headers")
    bindings, audio = {}, set()
    for name, dev in current["devices"].items():
        header = snapshot["headers"][name]
        node = route["route"]["ubuntu"]["devices"][name]
        require(len(header) == 6 and header[:3] == [IDENTITY[name], int(name in BRIDGES), PINS.get(name, 1)] and
                header[4] == node["command"].to_bytes(2, "little").hex(), "Ubuntu header mismatch")
        messages = []
        for number, mode in dev["vectors"].items():
            irq = current["irqs"][number]
            action = irq["actions"]
            if name in AUDIO:
                # Linux assigns ALSA card numbers in probe order. Require
                # both labels exactly once, keeping the PCI binding intact.
                require(dev["driver"] == "snd_hda_intel", "changed audio driver")
                audio.add(action)
                action = dev["driver"]
            messages.append([mode, irq["index"], action])
        bindings[name] = dict(driver=dev["driver"], members=dev["members"],
                              reset=evidence["first"]["peers"][name]["reset"], messages=sorted(messages))
    require(audio == {"snd_hda_intel:card0", "snd_hda_intel:card1"}, "ambiguous audio IRQ owners")
    return bindings


def obligations(observation, before, after, prior_boot, returned_boot):
    require(prior_boot != returned_boot, "no Ubuntu transition")
    bindings = ubuntu(before, prior_boot)
    require(bindings == ubuntu(after, returned_boot), "changed driver, shared group or interrupt owner")
    require(before["headers"] == after["headers"], "changed Ubuntu PCI headers")
    phases = observation["census"]["phases"]
    require(len(phases) == 4 and [len(p["masters"]) for p in phases] == [16, 16, 15, 15] and
            all(not p["message_enabled"] and not p["pending_seen"] for p in phases),
            "unexpected native master or message state")
    plan = observation["usb_plan"]
    require(plan["requester"] == USB and plan["published"] is False and plan["dma_granted"] is False and
            plan["interrupt_entries"] == 0 and observation["fence"]["held_until_exit_check"] is True,
            "unexpected controller or fence state")
    rows = {}
    for name in sorted(IDENTITY):
        header = before["headers"][name]
        native = [p["devices"][name] for p in phases]
        buses = native[0]["buses"].to_bytes(3, "little").hex() if name in BRIDGES else "-"
        require(header[5] == buses, "bridge scope differs from Ubuntu")
        masters = [name in p["masters"] for p in phases]
        require(masters == ([True, True, False, False] if name == CARD else [masters[0]]*4) and
                all(row["master"] is enabled and row["pin"] == header[2]
                    for row, enabled in zip(native, masters)), "native requester changed")
        rows[name] = dict(ubuntu=bindings[name], native_master=masters[-1],
                          native_pending_field=bool(native[-1]["pending"][0]),
                          modeled_pages=plan["retained_pages"] if name == USB else 0,
                          released=False)
    active = {name for name, row in rows.items() if row["native_master"]}
    require({USB, SATA} <= active and CARD not in active, "wrong recovery controller state")
    return dict(requesters=rows, enabled_without_model=sorted(active-{USB}),
                unbound_on_ubuntu_with_native_master=sorted(n for n in active if not bindings[n]["driver"]),
                enabled_without_pending_field=sorted(n for n in active if not rows[n]["native_pending_field"]),
                ubuntu_message_allocations=sum(len(b["messages"]) for b in bindings.values()),
                shared_gsi18=before["paths"]["evidence"]["routes"]["report"]["gsi18"],
                firmware_release_proven=False, prior_work_retired=False, independent_reset_proven=False,
                native_takeover_authorized=False)


def terminal_groups(report, paths):
    """Group by membership across Ubuntu boots, never a transient group number.

    These are dependencies to preserve, not native translation domains.
    Keep disabled siblings and inactive message allocations in the accounting.
    """
    rows = report["requesters"]
    groups = set()
    for name, row in rows.items():
        members = tuple(row["ubuntu"]["members"])
        require(name in members and members == tuple(sorted(set(members))) and
                all(n in rows and tuple(rows[n]["ubuntu"]["members"]) == members for n in members),
                "inconsistent release group")
        groups.add(members)
    require(len(groups) == paths["groups_with_msi_reservation"] and
            paths["recovery_controllers_on_same_remapper"] is True,
            "unmatched recovery groups")
    result = []
    for members in sorted(groups):
        enabled = [n for n in members if rows[n]["native_master"]]
        allocations = [m for n in members for m in rows[n]["ubuntu"]["messages"]]
        dependencies = [key for key in ("ubuntu_and_efi", "evidence_workspace")
                        if set(members).intersection(paths[key])]
        if set(members).intersection({PORT, CARD}):
            dependencies.append("wlan_path")
        if set(members).intersection(report["shared_gsi18"]):
            dependencies.append("shared_gsi18")
        result.append(dict(members=list(members), native_masters=enabled, dependencies=dependencies,
                           ubuntu_allocations=len(allocations),
                           ubuntu_allocations_without_handler=sum(not m[2] for m in allocations),
                           released=False))
    require(sum(g["ubuntu_allocations"] for g in result) == report["ubuntu_message_allocations"],
            "unaccounted Ubuntu allocation")
    return result


def retirement(report, paths, enabled):
    """Keep dependencies even when a source or its sibling no longer masters."""
    rows = report["requesters"]
    require(rows.keys() == IDENTITY.keys() and not any(r["released"] for r in rows.values())
            and not report["prior_work_retired"] and not paths["outstanding_work_retired"],
            "unexpected DMA retirement claim")
    active = set(enabled)
    require(len(enabled) == len(active) == 14 and {SATA, PORT} <= active and
            not active.intersection({USB, CARD, SMBUS}) and
            active == {n for n, r in rows.items() if r["native_master"]} - {USB},
            "changed post-halt masters")
    # A clear Transactions Pending sample is still not a posted-write drain.
    missing = {n for n, r in rows.items() if not r["native_pending_field"]}
    require(sorted(missing & (active | {USB})) == report["enabled_without_pending_field"] and
            USB in missing and not rows[USB]["ubuntu"]["reset"], "changed retirement evidence")
    require(paths["evidence_workspace"] == [USB] and
            paths["ubuntu_and_efi"] == [PARENTS[SATA[5:7]], SATA] and
            sorted(report["shared_gsi18"]) == sorted([CARD, SMBUS]), "changed recovery dependencies")

    def dependencies(sources):
        needed = set(sources)
        while True:
            old = needed.copy()
            for name in old:
                needed.update(rows[name]["ubuntu"]["members"])
                parent = PARENTS[name[5:7]]
                if parent != "pci0000:00":
                    needed.add(parent)
            require(needed <= rows.keys(), "unknown parent or sibling")
            if old == needed:
                return sorted(needed)

    return dict(active_without_pending_field=sorted(active & missing),
                active_with_clear_pending_samples=sorted(active - missing),
                disabled_still_held=sorted(rows.keys() - active),
                recovery_dependencies=dependencies([USB, SATA]),
                shared_interrupt_dependencies=dependencies(report["shared_gsi18"]),
                outstanding_work_retired=False, reset_authorized=False, memory_reuse_authorized=False)


def after_stop(report, paths, observation, text):
    from pro112_return_audit import timing

    profile = pro112_usb_dma if "usb_dma" in observation else pro112_usb_stop
    if "firmware_map" in observation:
        profile = pro112_fwmap
    screen = profile.witness(observation, text)
    first, last = timing(observation)
    usb = report["requesters"][USB]
    require(usb["native_master"] and not usb["native_pending_field"] and not usb["released"] and
            not report["native_takeover_authorized"] and not observation["usb_plan"]["published"],
            "unexpected terminal USB ownership")
    groups = terminal_groups(report, paths)
    # Keep the four pre-unmount censuses immutable. Only the independent
    # terminal evidence can change the later Command observation.
    enabled = sorted(n for n, row in report["requesters"].items() if row["native_master"])
    if "usb_dma" in screen:
        enabled.remove(USB)
        require(enabled == report["enabled_without_model"], "unmatched terminal master set")
    result = dict(witness=screen, init_misses=observation["usb_stop"]["init_misses"],
                usb_bus_master_enabled=USB in enabled, usb_pages_pinned=observation["usb_plan"]["pinned_pages"],
                usb_dma_revocation_proven=False, dma_isolation=observation["dma_isolation"],
                ubuntu_groups=groups, continuous_irq_proven=False,
                independent_recovery_proven=paths["independent_recovery_proven"],
                native_takeover_authorized=False)
    if "drain_check" in observation:
        # The original sampler is no longer the last VT-d observation.
        result.update(pre_fence_sample_to_first_check_us=first,
                      pre_fence_sample_to_exit_check_us=last,
                      drain_inventory=pro112_drain_check.describe(observation))
    else:
        result.update(last_remapper_read_to_first_fence_check_us=first,
                      last_remapper_read_to_logged_exit_check_us=last)
    if "firmware_map" in observation:
        result["firmware_map"] = observation["firmware_map"]
    if "efi_clients" in observation:
        result["efi_clients"] = observation["efi_clients"]
    if "usb_dma" in screen:
        result["masters_after_usb_fence"] = enabled
        result["retirement"] = retirement(report, paths, enabled)
    return result


def review(root, payloads, screen=None):
    """Return the verified inputs with their report for paired offline comparisons."""
    def read(name):
        return json.loads((root / (name + ".json")).read_text())

    run = read("run")
    verifier = next((profile for profile in (pro112_eficlients, pro112_fwmap, pro112_drain_check, pro112_usb_dma, pro112_usb_stop, pro112_usb_owner,
                                               pro112_usb_idle, pro112_usb_events,
                                               pro112_irq_quiet,
                                               pro112_usb_span, pro112_usb_plan)
                     if list(profile.MARKERS) == run["expected_receipts"]), None)
    if run["expected_receipts"] in (list(pro112_eficlients.LEGACY_MARKERS), list(pro112_eficlients.DISK_MARKERS),
                                     list(pro112_eficlients.CHILD_MARKERS)):
        verifier = pro112_eficlients
    require(verifier is not None, "unknown USB hold profile")
    require(screen is None or verifier in (pro112_eficlients, pro112_fwmap, pro112_drain_check, pro112_usb_dma, pro112_usb_stop), "screen requires a terminal USB return")
    result = verifier.verify_return(root, payloads)
    after = read("peers-after")
    before = read("peers-before")
    report = obligations(result["observation"], before, after,
                         run["prior_boot_id"], read("ubuntu-after")["boot_id"])
    if screen is not None:
        report["terminal"] = after_stop(report, after["paths"]["report"], result["observation"],
                                        screen.read_text())
    return dict(run=run, before=before, after=after, observation=result["observation"], report=report)


def verify(root, payloads, screen=None):
    return review(root, payloads, screen)["report"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path, required=True)
    parser.add_argument("--screen", type=Path, help="PASS lines from the matching USB stop or DMA photo")
    args = parser.parse_args()
    print(json.dumps(verify(args.folder, args.payloads, args.screen), indent=2))
