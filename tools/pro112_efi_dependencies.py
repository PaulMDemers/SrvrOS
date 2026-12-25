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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--payloads", type=Path, required=True)
    parser.add_argument("--screen", type=Path, required=True)
    args = parser.parse_args()
    verified = review(args.folder, args.payloads, args.screen)
    print(json.dumps(dependencies(verified["observation"]["efi_clients"]["tree"]), indent=2))
