"""Match EFI PCI I/O users with the fenced Pro11,2 hardware observations."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_smc_timer import MARKER as TIMER
from pro112_usb_plan import DISK, LINK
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
TRACE = "pro112-efistage:"
TRACE_MARKERS = (*CHILD_MARKERS, TRACE)
ORIGIN = "pro112-efiorigin:"
ORIGIN_MARKERS = (*TRACE_MARKERS, ORIGIN)
ORIGIN_ROW = re.compile(ORIGIN + "".join(f" {k}=(0|[1-9][0-9]{{0,9}})" for k in
                        "interfaces matched path_entries network_entries path_opens network_opens".split()))
TREE = "pro112-efitree:"
EDGE = "pro112-efiedge:"
TREE_MARKERS = (*ORIGIN_MARKERS, TREE)
TREE_ROW = re.compile(TREE + "".join(f" {k}=(0|[1-9][0-9]{{0,3}})" for k in
                                    "nodes agents edges protocols entries classes".split()))
EDGE_ROW = re.compile(EDGE + "".join(f" {k}=(0|[1-9][0-9]{{0,9}})" for k in
                                    "source slot class mode agent parent child targets peers opens".split()))
REFS = "pro112-efirefs:"
REF = "pro112-efiref:"
REFS_MARKERS = (*TREE_MARKERS, REFS)
TIMER_MARKERS = (*REFS_MARKERS, TIMER)
LINK_MARKERS = (*TIMER_MARKERS, LINK)
REFS_ROW = re.compile(REFS + r" entries=(0|[1-9][0-9]?) additional_agents=(0|[1-9][0-9]?)")
REF_ROW = re.compile(REF + "".join(f" {k}=(0|[1-9][0-9]{{0,9}})" for k in
                                  "index mode agent node controller parent targets peers path opens".split()))
PROFILES = (LEGACY_MARKERS, MARKERS, DISK_MARKERS, CHILD_MARKERS, TRACE_MARKERS, ORIGIN_MARKERS,
            TREE_MARKERS, REFS_MARKERS, TIMER_MARKERS, LINK_MARKERS)
FAULT = "pro112-efifault:"
STAGES = ("", "inventory", "PCI clients before", "open and locate PCI", "agent relationships",
          "child protocols before", "child clients before", "PCI observation", "close PCI",
          "repeat inventory", "PCI clients after", "child protocols after", "child clients after",
          "compare child clients", "pre-open networks", "match pre-open clients",
          "capture dependencies", "verify dependencies")
REASONS = ("", "no PCI", "limit", "provider count", "open protocol information", "no buffer",
           "unexpected client", "missing agent", "open mode", "drift", "missing child", "self child",
           "duplicate", "protocols per handle", "missing GUID", "PCI child", "route", "child topology",
           "close", "PCI read", "link", "identity", "overflow", "unexpected child clients",
           "missing network or protocol", "pre-open client drift", "invalid image reference", "boot device")
GROUP = "pro112-efigroup:"
GROUP_ROW = re.compile(GROUP + "".join(f" {k}=(0|[1-9][0-9]{{0,2}})" for k in
                                       "flags entries first classes unknown modes anonymous managing parent targets".split()))
FAULT_ROW = re.compile(FAULT + "".join(f" {k}=(0|[1-9][0-9]{{0,4}})" for k in
                                       "stage reason status index listed classes opened closed".split()))
CLASSES = ("DevicePath", "SimpleNetwork", "ManagedNetwork", "ManagedNetworkServiceBinding",
           "BlockIo", "SimpleFileSystem", "SimpleTextInput", "SimpleTextOutput")
CHILD_ROW = re.compile(CHILD + r" protocols=([0-9]{1,2}) known=([0-9]{1,3}) entries=([0-9]{1,3}) "
                       r"opens=([0-9]{1,10}) modes=([0-9]{1,2}) managing=([0-9]{1,3}) "
                       r"other=([0-9]{1,3}) targets=([0-9]{1,2})")
LINK_ROW = re.compile(LINKS + r" drivers=([0-9]{1,3}) children=([0-9]{1,3}) linked=([0-9]{1,3}) "
                      r"pci_children=([0-9]{1,3}) shared=([0-9]{1,3}) targets=([0-9]{1,2})")
TARGETS = (CARD, PORT, SMBUS, USB, SATA, RP05)
HEADER = re.compile(PREFIX + r" release=0x([0-9a-f]{16}) checked=([0-9]{1,3}) closed=([0-9]{1,3}) "
                    r"iommu=([0-9]{1,3}) watchdog=([0-9]{1,3})(?: links=1(?: child=1(?: trace=1(?: origin=1(?: tree=1(?: refs=1)?)?)?)?)?)? authority=none")
ROW = re.compile(PREFIX + r" rid=([0-9]{1,5}) present=([01]) entries=([0-9]{1,3}) "
                 r"opens=([0-9]{1,10}) modes=([0-9]{1,2})")


def extract(log):
    lines = log.splitlines()
    require(FAULT not in log and GROUP not in log, "refused EFI inventory")
    indices = [i for i, line in enumerate(lines) if any(k in line for k in
               (PREFIX, LINKS, CHILD, TRACE, ORIGIN, TREE, EDGE, REFS, REF, "pro112-efipci:"))]
    require(8 <= len(indices) <= 94 and indices[-1]-indices[0] == len(indices)-1, "incomplete or split EFI client inventory")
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


def origin_report(line, child):
    match = ORIGIN_ROW.fullmatch(line)
    require(match, "malformed EFI origin")
    interfaces, matched, path, network, path_opens, network_opens = map(int, match.groups())
    n = child["entries"]
    require(interfaces <= 16 and matched == int(bool(child["protocols"])) and
            max(path, network) <= 128 and path+network <= n and
            (not matched or (interfaces and {"DevicePath", "SimpleNetwork"} <= set(child["classes"]))) and
            bool(path_opens) == bool(network_opens), "invalid EFI origin counts")
    if path_opens:
        counted = path_opens+network_opens
        require(path and network and child["modes"] & 2 and
                n-child["management_entries"] >= 2+(child["modes"] & 5).bit_count() and
                counted+n-2 <= child["opens"] and (n != 2 or counted == child["opens"]),
                "invalid pre-existing image references")
    return dict(interfaces=interfaces, matched=bool(matched), path_entries=path, network_entries=network,
                path_image_opens=path_opens, network_image_opens=network_opens,
                creator_proven=False, close_authorized=False, disconnect_authorized=False)


def management_report(rows, report):
    summary = TREE_ROW.fullmatch(rows[0])
    require(summary, "missing EFI dependency summary")
    nodes, agents, edges, protocols, entries, classes = map(int, summary.groups())
    child = report["child"]
    known = sum(1 << i for i, name in enumerate(CLASSES) if name in child["classes"])
    native = bool(child["protocols"])
    require(len(rows) == edges+1 and agents <= edges <= 64 and nodes <= 32 and
            bool(nodes) == native, "invalid EFI dependency size")
    extra = nodes-int(native)
    require(child["protocols"]+extra <= protocols <= child["protocols"]+64*extra and
            child["entries"] <= entries <= child["entries"]+256*extra and classes < 256 and
            not known & ~classes and (classes & ~known).bit_count() <= protocols-child["protocols"],
            "invalid EFI descendant totals")
    devices = report["devices"]
    eligible = sum(1 << i for i, key in enumerate(TARGETS) if devices[key]["modes"] & 56)
    unnamed = report["checked"]-sum(row["present"] for row in devices.values())
    scope, slots, management = {}, {}, []
    discovered = int(native)
    last = (0, 0)
    root_modes = root_targets = root_opens = root_edges = parents = 0
    for row in rows[1:]:
        m = EDGE_ROW.fullmatch(row)
        require(m, "malformed EFI management edge")
        source, slot, kind, mode, agent, parent, target, mask, peers, opens = map(int, m.groups())
        key = (source, slot)
        require(1 <= source <= discovered and 1 <= slot <= 64 and last <= key and
                kind.bit_count() <= 1 and not kind & ~classes and slots.setdefault(key, kind) == kind and
                mode in (8, 16, 32, 48) and 0 < opens < 1 << 32 and
                bool(target) == (mode == 8) and target != source and target <= discovered+1,
                "invalid EFI management edge")
        require(1 <= agent <= len(scope)+1 and parent <= 1 and (not parent or mask & 1) and
                not mask & ~eligible and mask.bit_count() <= peers <= mask.bit_count()+unnamed and
                scope.setdefault(agent, (parent, mask, peers)) == (parent, mask, peers),
                "invalid EFI agent identity")
        discovered = max(discovered, target)
        last = key
        if source == 1:
            require(slot <= child["protocols"] and not kind & ~known, "wrong WLAN protocol")
            root_edges += 1
            parents += parent
            root_modes |= mode
            root_targets |= mask
            root_opens += opens
        management.append(dict(source=source, protocol=slot, protocol_class=CLASSES[kind.bit_length()-1] if kind else None,
                               mode=mode, agent=agent, parent_agent=bool(parent), child=target, opens=opens,
                               shared_targets=[v for i, v in enumerate(TARGETS) if mask & (1 << i)],
                               other_pci_functions=peers-mask.bit_count()))
    require(nodes == discovered and agents == len(scope) and sum(t[0] for t in scope.values()) <= 1 and
            edges-root_edges <= entries-child["entries"] and root_edges == child["management_entries"] and
            parents == root_edges-child["other_agent_entries"] and root_modes == child["modes"] & 56 and
            root_targets == sum(1 << i for i, key in enumerate(TARGETS) if key in child["shared_targets"]) and
            root_opens+child["entries"]-root_edges <= child["opens"], "inconsistent EFI management graph")
    return dict(nodes=nodes, agents=agents, protocols=protocols, entries=entries, edges=management,
                classes=[k for i, k in enumerate(CLASSES) if classes & (1 << i)], disconnect_authorized=False)


def reference_report(rows, report):
    """Recover relationships within this boot only. Never infer a transmitter."""
    header = REFS_ROW.fullmatch(rows[0])
    require(header, "missing EFI network reference summary")
    count, extra = map(int, header.groups())
    tree, origin, child = report["tree"], report["origin"], report["child"]
    root = [e for e in tree["edges"] if e["source"] == 1]
    managers = sum(e["protocol_class"] == "SimpleNetwork" for e in root)
    image = int(bool(origin["network_image_opens"]))
    accounted = len(root) + 2*image + count
    require(len(rows) == count+1 and extra <= count <= 16 and
            count+managers+image == origin["network_entries"] and accounted <= child["entries"],
            "incomplete EFI network records")
    opens = sum(e["opens"] for e in root) + origin["path_image_opens"] + origin["network_image_opens"]
    eligible = sum(1 << i for i, key in enumerate(TARGETS) if report["devices"][key]["modes"] & 56)
    unnamed = report["checked"]-sum(row["present"] for row in report["devices"].values())
    scope = {e["agent"]: (e["parent_agent"], e["shared_targets"], e["other_pci_functions"]) for e in tree["edges"]}
    parents = {e["agent"] for e in tree["edges"] if e["parent_agent"]}
    path_agents = {e["agent"] for e in root if e["protocol_class"] == "DevicePath"}
    identities, nodes, refs = {}, {}, []
    agents = tree["agents"]
    modes = {1: "by_handle_protocol", 2: "get_protocol", 4: "test_protocol"}
    for i, line in enumerate(rows[1:], 1):
        m = REF_ROW.fullmatch(line)
        require(m, "malformed EFI network reference")
        index, mode, agent, node, controller, parent, mask, peers, path, n = map(int, m.groups())
        require(index == i and mode in modes and mode & child["modes"] and 0 < n < 1 << 32 and
                agent <= agents+1 and node <= tree["nodes"] and (controller <= tree["nodes"] or controller == 255)
                and max(parent, path) <= 1 and not mask & ~eligible and
                mask.bit_count() <= peers <= mask.bit_count()+unnamed and (not parent or mask & 1)
                and (agent or not (node or parent or peers or path)), "invalid EFI network reference")
        agents = max(agents, agent)
        shared = [key for bit, key in enumerate(TARGETS) if mask & (1 << bit)]
        pci = bool(parent), shared, peers-mask.bit_count()
        if parent:
            parents.add(agent)
        require(len(parents) <= 1 and scope.setdefault(agent, pci) == pci and
                (agent not in path_agents or path) and identities.setdefault(agent, (node, path)) == (node, path)
                and (not node or nodes.setdefault(node, agent) == agent), "inconsistent EFI reference identity")
        opens += n
        refs.append(dict(mode=modes[mode], opens=n, agent=agent or None,
                         management_agent=0 < agent <= tree["agents"], agent_node=node or None,
                         controller="outside_tree" if controller == 255 else controller or None,
                         parent_agent=bool(parent), shared_targets=shared, other_pci_functions=pci[2],
                         device_path_agent=bool(path)))
    require(agents == tree["agents"]+extra and opens+child["entries"]-accounted <= child["opens"],
            "inconsistent EFI network reference totals")
    return dict(entries=refs, additional_agents=extra, close_authorized=False, disconnect_authorized=False)


def inventory(rows):
    header = HEADER.fullmatch(rows[0])
    require(header and rows[-1].startswith("pro112-efipci: release=0x"+header[1]+" "), "EFI image mismatch")
    require((" links=1 " in rows[0]) == (len(rows) >= 9), "missing or unexpected EFI links")
    require((" child=1 " in rows[0]) == (len(rows) >= 10), "missing or unexpected EFI child report")
    require((" trace=1 " in rows[0]) == (len(rows) >= 11), "missing or unexpected EFI trace")
    require((" origin=1 " in rows[0]) == (len(rows) >= 12), "missing or unexpected EFI origin")
    require((" tree=1 " in rows[0]) == (len(rows) >= 13), "missing or unexpected EFI dependencies")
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
    if len(rows) >= 10:
        result["child"] = child_report(rows[8], devices, result["relationships"])
    if len(rows) >= 11:
        child = result["child"]
        known = sum(1 << i for i, name in enumerate(CLASSES) if name in child["classes"])
        require(rows[9] == f"{TRACE} complete=1 listed={child['protocols']} classes={known} "
                f"opened={checked} closed={closed}", "inconsistent EFI completion trace")
        result["trace_complete"] = True
    if len(rows) >= 12:
        result["origin"] = origin_report(rows[10], result["child"])
    if len(rows) >= 13:
        end = next((i for i, row in enumerate(rows) if REFS in row), len(rows)-1)
        require((" refs=1 " in rows[0]) == (end < len(rows)-1), "missing or unexpected network references")
        result["tree"] = management_report(rows[11:end], result)
        if end < len(rows)-1:
            result["references"] = reference_report(rows[end:-1], result)
    return result


def vm(log, release, *, legacy=False):
    pro112_efipci.vm(log, release)
    report = inventory(extract(log))
    require(("relationships" in report) != legacy, "wrong EFI agent profile")
    require(report["release"] == release and not all(report["devices"][k]["present"] for k in (PORT, CARD))
            and LINK not in log and TIMER not in log and DISK not in log and fw.PREFIX not in log and "pro112-fence:" not in log, "unexpected Mac route on VM")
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


def refused_groups(rows, count, known):
    """Decode only stable, wholly compared child records that failed policy."""
    require(len(rows) == 4, "missing EFI refusal groups")
    groups = []
    for i, row in enumerate(rows):
        match = GROUP_ROW.fullmatch(row)
        require(match, "malformed EFI refusal group")
        flags, n, first, bits, unknown, modes, anonymous, managing, parent, targets = map(int, match.groups())
        require(flags == i and n <= 256 and first <= count and bool(first) == bool(n) and
                not bits & ~known and unknown <= n and bool(bits) == (n > unknown) and
                bits.bit_count() <= n-unknown and (not unknown or known.bit_count() < count) and
                modes < 64 and bool(modes & 56) == bool(managing) and
                (modes & 56).bit_count() - int(modes & 48 == 48) <= managing <= n and
                bool(modes & 7) == (n > managing) and (modes & 7).bit_count() <= n-managing and
                anonymous <= n-managing and parent <= managing and targets < 64 and
                (not targets or managing) and (not parent or targets & 1) and
                (not flags & 2 or not (anonymous or parent or targets)), "inconsistent EFI refusal group")
        groups.append(dict(zero_opens=bool(i & 1), observer_agent=bool(i & 2), entries=n,
                           first_protocol=first, classes=[k for j, k in enumerate(CLASSES) if bits & (1 << j)],
                           unclassified_entries=unknown, modes=modes, anonymous_entries=anonymous,
                           management_entries=managing, parent_agent_entries=parent,
                           shared_targets=[k for j, k in enumerate(TARGETS) if targets & (1 << j)]))
    total = sum(g["entries"] for g in groups)
    require(groups[0]["entries"] < total <= min(256, count*128), "missing or excess refused clients")
    return groups


def refusal(boot, final):
    """Only for reviewing the USB evidence of a rejected client inventory."""
    result = dict(rejected=9, inventory_verified=False, disconnect_authorized=False,
                  native_takeover_authorized=False)
    for phase, log in enumerate((boot, final)):
        rows = [s for s in log.splitlines() if "pro112-efi" in s]
        require(len(rows) in (1, 2, 6) and rows[0] == "pro112-efipci: rejected=9" and DISK in log and
                "\n".join(rows) in log and log.index(rows[-1]) < log.find(fw.PREFIX+" phase=0 "),
                "wrong EFI refusal profile")
        if not phase:
            first = rows
        require(rows == first, "changed EFI refusal")
    if len(rows) == 1:
        return result
    m = FAULT_ROW.fullmatch(rows[1])
    require(m, "malformed EFI failure")
    stage, reason, status, index, count, bits, opened, closed = map(int, m.groups())
    require(0 < stage < len(STAGES) and (0 < reason < len(REASONS) or reason == 255) and
            status <= 65535 and bool(status) == (reason in (4, 13)) and
            (reason != 4 or stage in (2, 6, 10, 12, 14, 16, 17)) and (reason != 13 or stage in (5, 11, 16, 17)) and
            count <= 64 and bits < 256 and bits.bit_count() <= count and
            (not count or stage >= 5) and closed <= opened <= 128 and
            (not opened or stage >= 3) and (stage <= 8 or stage == 16 or closed == opened) and
            (stage != 8 or closed < opened), "invalid EFI failure counts")
    if reason == 23:
        require(stage == 13 and opened and count, "wrong EFI refusal stage")
        result["child_groups"] = refused_groups(rows[2:], count, bits)
    else:
        require(len(rows) == 2, "unexpected EFI refusal groups")
    require((reason in (24, 25, 26)) == (stage == 15), "wrong pre-open failure")
    require(reason != 27 or stage in (4, 16), "wrong boot-device refusal stage")
    if stage in (16, 17):
        require(opened and count and (1 if stage == 16 else 2) <= index <= 32 and
                (reason not in (4, 13) or index >= 2), "invalid dependency index")
    elif stage == 14:
        require(not (opened or count) and index <= 32 and (reason != 4 or index), "invalid early capture")
    elif stage == 15:
        require(count and opened and index <= 2 and (reason == 24 or index), "invalid origin comparison")
    elif stage in (2, 3, 10):
        require(1 <= index <= 128, "invalid PCI failure index")
    elif stage in (5, 11):
        require(index <= 64 and (not index or index == count+1), "invalid protocol list index")
    elif stage in (6, 12):
        require(1 <= index <= count, "invalid child failure index")
    else:
        require(not index, "unexpected EFI failure index")
    result.update(stage=STAGES[stage], reason=REASONS[reason] if reason != 255 else "other",
                  status=status, index=index, listed=count, opened=opened, closed=closed,
                  observed_classes=[name for i, name in enumerate(CLASSES) if bits & (1 << i)])
    return result


def rejected_session(folder):
    # Deliberately separate from session() and from all acceptance paths.
    return fw.session(folder, rejected_clients=True)


def session(folder):
    return fw.session(folder, eficlients=True)


def verify_return(root, archive):
    run = json.loads((root / "run.json").read_text())
    legacy = run.get("expected_receipts") == list(LEGACY_MARKERS)
    markers = next((m for m in PROFILES
                    if run.get("expected_receipts") == list(m)), None)
    require(markers is not None, "unknown EFI client profile")
    result = inventory_return(root, archive, markers, session)
    require(result["observation"].get("usb_plan", {}).get("direct_workspace", False) == (DISK in markers),
            "wrong workspace profile")
    require(("smc_timer" in result["observation"]) == (TIMER in markers), "wrong SMC timer profile")
    require(("link" in result["observation"].get("usb_plan", {})) == (LINK in markers),
            "wrong USB link profile")
    clients = result["observation"]["efi_clients"]
    require(("relationships" in clients) != legacy, "wrong EFI agent profile")
    require(("child" in clients) == (CHILD in markers), "wrong EFI child profile")
    require(clients.get("trace_complete", False) == (TRACE in markers), "wrong EFI trace profile")
    require(("origin" in clients) == (ORIGIN in markers), "wrong EFI origin profile")
    require(("tree" in clients) == (TREE in markers), "wrong EFI dependency profile")
    require(("references" in clients) == (REFS in markers), "wrong EFI network reference profile")
    require(result["observation"]["efi_clients"]["release"] == run["release"], "wrong EFI release")
    manifest = json.loads((archive / run["release"] / "manifest.json").read_text())
    require("loader/P112PCI.EFI" in manifest["sha256"], "missing EFI observer")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path)
    parser.add_argument("--screen", type=Path)
    parser.add_argument("--refused", action="store_true", help="review a rejected session folder, always exits 1")
    args = parser.parse_args()
    if args.refused:
        if args.payloads or args.screen:
            parser.error("--refused is for an incomplete session only")
        print(json.dumps(rejected_session(args.folder), indent=2))
        raise SystemExit(1)
    if args.screen and not args.payloads:
        parser.error("--screen requires --payloads")
    result = verify_return(args.folder, args.payloads) if args.payloads else session(args.folder)
    if args.screen:
        result["terminal_witness"] = fw.witness(result["observation"], args.screen.read_text())
    print(json.dumps(result, indent=2))
