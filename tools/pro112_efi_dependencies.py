"""Review one verified native WLAN management graph offline. Never authorize a disconnect."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from pro112_binding import require
from pro112_peer_release import review


def dependencies(tree):
    """Restrict analysis to a single rooted tree with unambiguous driver records.

    Ordinals are local to one capture. Protocol slots are local to one handle.
    The same agent can manage several protocols and several controllers.
    """
    require(tree and tree["disconnect_authorized"] is False and 1 <= tree["nodes"] <= 32 and
            1 <= len(tree["edges"]) <= 64, "need a native management inventory")
    nodes = set(range(1, tree["nodes"]+1))
    drivers, links = {}, {}
    controllers = defaultdict(set)
    unknown, shared = set(), set()
    for edge in tree["edges"]:
        source, agent, child = edge["source"], edge["agent"], edge["child"]
        slot = source, edge["protocol"]
        require(source in nodes and 1 <= agent <= tree["agents"] and edge["opens"] == 1,
                "ambiguous controller or repeated open")
        if edge["protocol_class"] is None:
            unknown.add(slot)
        if edge["parent_agent"] or edge["shared_targets"] or edge["other_pci_functions"]:
            shared.add(agent)
        if edge["mode"] == 8:
            require(child in nodes and child not in (1, source) and child not in links,
                    "ambiguous child controller")
            links[child] = slot, agent
        else:
            require(edge["mode"] in (16, 48) and child == 0 and slot not in drivers,
                    "missing or ambiguous managing driver")
            drivers[slot] = agent
            controllers[agent].add(source)
    require(set(links) == nodes-{1} and set(controllers) == set(range(1, tree["agents"]+1)),
            "incomplete dependencies")
    parents = {}
    for child, (slot, agent) in links.items():
        require(drivers.get(slot) == agent, "child lacks a matching driver on the same protocol")
        parents[child] = slot[0]
    depths = {1: 0}
    for node in sorted(nodes):
        path = []
        while node not in depths:
            require(node not in path, "cyclic management dependency")
            path.append(node)
            node = parents[node]
        for child in reversed(path):
            depths[child] = depths[parents[child]] + 1
    return dict(driver_records=len(drivers), child_records=len(links),
                controller_agent_pairs=sum(map(len, controllers.values())),
                direct_agents=sorted(a for a, handles in controllers.items() if 1 in handles),
                multi_controller_agents={str(a): sorted(handles) for a, handles in controllers.items()
                                         if len(handles) > 1},
                layers=[sum(d == i for d in depths.values()) for i in range(max(depths.values())+1)],
                leaf_handles=len(nodes-set(parents.values())), unclassified_slots=len(unknown),
                shared_pci_agents=sorted(shared), disconnect_authorized=False)


def network_clients(clients):
    """Count records, not open counts, callers or packets. Only use the matched root."""
    tree, origin = clients["tree"], clients["origin"]
    dependencies(tree)
    require(origin["matched"] and origin["interfaces"] == 1 and
            origin["network_image_opens"] and origin["path_image_opens"] and
            not origin["close_authorized"] and not origin["disconnect_authorized"],
            "need matched pre-existing image references")
    root = [e for e in tree["edges"] if e["source"] == 1]
    require(len(root) == clients["child"]["management_entries"], "changed root management count")
    counts = {}
    for kind, key in (("SimpleNetwork", "network"), ("DevicePath", "path")):
        group = [e for e in root if e["protocol_class"] == kind]
        slots = {e["protocol"] for e in group}
        require(len(slots) == 1 and all(e["protocol_class"] == kind for e in root if e["protocol"] in slots),
                "ambiguous root protocol")
        # matchEarly verified one image entry with this open count across
        # three snapshots. Repeated opens on that entry do not consume slots.
        entries = origin[key + "_entries"]
        require(entries >= len(group) + 1, "management and image entries exceed origin")
        counts[kind] = dict(entries=entries, management=len(group), image_opens=origin[key + "_image_opens"],
                            other_entries=entries-len(group)-1)

    children = defaultdict(list)
    for e in tree["edges"]:
        if e["child"]:
            children[e["source"]].append(e["child"])

    def size(node):
        return 1 + sum(size(child) for child in children[node])

    branches = {}
    for e in root:
        if e["protocol_class"] != "SimpleNetwork" or not e["child"]:
            continue
        child = e["child"]
        managers = [m["agent"] for m in tree["edges"] if m["source"] == child and
                    m["protocol_class"] == "ManagedNetwork" and not m["child"]]
        require(len(managers) == 1, "missing or ambiguous managed network driver")
        branches[str(child)] = dict(driver=managers[0], handles_including_child=size(child))
    require(branches, "no managed network branches")
    return dict(protocols=counts, managed_network_branches=branches, transmitters_identified=False,
                submission_history_available=False, buffer_returns_available=False, disconnect_authorized=False)


def transmit(observation):
    """Align the immutable network inventory with the later endpoint samples."""
    from pro112_peer_routes import CARD

    result = network_clients(observation["efi_clients"])
    refs = observation["efi_clients"].get("references")
    if refs is not None:
        require(len(refs["entries"]) == result["protocols"]["SimpleNetwork"]["other_entries"] and
                not refs["close_authorized"] and not refs["disconnect_authorized"], "unexpected SNP classification")
        result["network_references"] = refs
    phases = observation["census"]["phases"]
    rows = [phase["devices"][CARD] for phase in phases]
    fence = observation["fence"]
    before, after, held, last = fence["checked_us"]
    require([r["command"] for r in rows] == [6, 6, 0x402, 0x402] and
            all(r["pending"] == [1, 1] for r in rows) and
            phases[1]["end"] <= before < after < held <= phases[2]["begin"] and
            phases[2]["end"] < last <= phases[3]["begin"] and
            not fence["engine_idle_proven"] and not observation["census"]["prior_work_drained"] and
            not observation["drain_check"]["drain_completion_observed"], "unexpected WLAN retirement evidence")
    result.update(clear_pending_samples=sum(len(r["pending"]) for r in rows),
                  command_report_interval_us=after-before, prior_work_retired=False, memory_reuse_authorized=False)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path, required=True)
    parser.add_argument("--screen", type=Path, required=True)
    parser.add_argument("--transmit", action="store_true", help="compare root network records and PCI observations")
    args = parser.parse_args()
    verified = review(args.folder, args.payloads, args.screen)
    observation = verified["observation"]
    result = transmit(observation) if args.transmit else dependencies(observation["efi_clients"]["tree"])
    print(json.dumps(result, indent=2))
