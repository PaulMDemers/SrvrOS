"""A paired EFI graph is evidence of dependencies only."""
import unittest

from pro112_efi_dependencies import dependencies, network_clients, reference_roles, transmit
from pro112_peer_routes import CARD


def sample():
    def edge(source, protocol, agent, child=0):
        return dict(source=source, protocol=protocol, agent=agent, child=child, mode=8 if child else 16,
                    opens=1, protocol_class=None, parent_agent=False, shared_targets=[], other_pci_functions=0)

    return dict(nodes=3, agents=2, disconnect_authorized=False, edges=[
        edge(1, 4, 1, 2), edge(1, 4, 1), edge(1, 5, 1), edge(2, 1, 2),
        edge(2, 1, 2, 3), edge(3, 1, 2)])


class Dependencies(unittest.TestCase):
    def test_group_without_collapsing_handles(self):
        result = dependencies(sample())
        self.assertEqual(result, dict(driver_records=4, child_records=2, controller_agent_pairs=3,
                                      direct_agents=[1], multi_controller_agents={"2": [2, 3]},
                                      layers=[1, 1, 1], leaf_handles=1, unclassified_slots=4,
                                      shared_pci_agents=[], disconnect_authorized=False))

    def test_pci_overlap(self):
        for change in (dict(parent_agent=True), dict(shared_targets=["02:00.0"]), dict(other_pci_functions=1)):
            tree = sample()
            tree["edges"][4].update(change)
            result = dependencies(tree)
            self.assertEqual(result["shared_pci_agents"], [2])
            self.assertFalse(result["disconnect_authorized"])

    def test_ambiguous_or_unmatched(self):
        for index, change in [(0, dict(child=1)), (0, dict(child=3)), (0, dict(protocol=3)),
                              (0, dict(agent=2)), (1, dict(mode=32)), (2, dict(protocol=4)),
                              (3, dict(opens=2)), (3, dict(source=1)), (5, dict(agent=3))]:
            tree = sample()
            tree["edges"][index].update(change)
            with self.subTest(index=index, change=change), self.assertRaises(ValueError):
                dependencies(tree)

    def test_unreachable_cycle(self):
        tree = sample()
        tree["edges"][0].update(source=3, protocol=1, agent=2)
        with self.assertRaisesRegex(ValueError, "cyclic"):
            dependencies(tree)

    def test_no_native_observation(self):
        for tree in (None, dict(sample(), nodes=0), dict(sample(), disconnect_authorized=True),
                     dict(sample(), nodes=4), dict(sample(), agents=3)):
            with self.assertRaises(ValueError):
                dependencies(tree)


class NetworkClients(unittest.TestCase):
    def setUp(self):
        tree = sample()
        for edge, kind in zip(tree["edges"], ("SimpleNetwork", "SimpleNetwork", "DevicePath",
                                              "ManagedNetwork", "ManagedNetwork", None), strict=True):
            edge["protocol_class"] = kind
        self.clients = dict(tree=tree, child=dict(management_entries=3),
                            origin=dict(interfaces=1, matched=True, network_entries=6, path_entries=4,
                                        network_image_opens=3, path_image_opens=1,
                                        disconnect_authorized=False, close_authorized=False))
        phases = [dict(begin=t, end=t+1, devices={CARD: dict(command=cmd, pending=[1, 1])})
                  for t, cmd in ((1, 6), (3, 6), (10, 0x402), (14, 0x402))]
        self.obs = dict(efi_clients=self.clients, census=dict(phases=phases, prior_work_drained=False),
                        fence=dict(checked_us=[5, 7, 9, 13], engine_idle_proven=False),
                        drain_check=dict(drain_completion_observed=False))

    def test_earlier_inventory_lacks_management_tree(self):
        del self.clients["tree"]
        with self.assertRaisesRegex(ValueError, "need a native management inventory"):
            transmit(self.obs)

    def test_records_not_open_counts(self):
        result = transmit(self.obs)
        self.assertNotIn("network_references", result)
        self.assertEqual(result["protocols"]["SimpleNetwork"],
                         dict(entries=6, management=2, image_opens=3, other_entries=3))
        self.assertEqual(result["managed_network_branches"], {"2": dict(driver=2, handles_including_child=2)})
        self.assertEqual(result["command_report_interval_us"], 2)
        self.assertEqual(result["clear_pending_samples"], 8)
        for key in ("transmitters_identified", "prior_work_retired", "memory_reuse_authorized",
                    "disconnect_authorized", "submission_history_available", "buffer_returns_available"):
            self.assertIs(result[key], False)

    def test_reference_report_requires_all_other_entries(self):
        rows = [dict(mode=mode, opens=n) for mode, n in
                (("by_handle_protocol", 1), ("get_protocol", 3), ("test_protocol", 1))]
        refs = dict(entries=rows, close_authorized=False, disconnect_authorized=False)
        self.clients["references"] = refs
        result = transmit(self.obs)
        self.assertEqual(result["network_references"], refs)
        self.assertFalse(result["transmitters_identified"] or result["prior_work_retired"])
        for change in (dict(entries=rows[:-1]), dict(entries=rows + rows[:1]),
                       dict(close_authorized=True), dict(disconnect_authorized=True)):
            self.clients["references"] = dict(refs, **change)
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, "SNP classification"):
                transmit(self.obs)

    def test_join_by_agent_across_branches_and_unclassified_slots(self):
        with self.assertRaisesRegex(ValueError, "no individual"):
            reference_roles(self.obs)
        tree = self.clients["tree"]
        tree["nodes"] = 4
        tree["edges"].extend([dict(tree["edges"][0], child=4), dict(tree["edges"][3], source=4)])
        self.clients["child"]["management_entries"] += 1
        self.clients["origin"]["network_entries"] += 1
        rows = [dict(mode="get_protocol", opens=n, controller=1, agent=a, management_agent=a is not None)
                for a, n in ((2, 4), (1, 2), (None, 1))]
        self.clients["references"] = dict(entries=rows, close_authorized=False, disconnect_authorized=False)
        result = reference_roles(self.obs)
        self.assertEqual(result["reference_opens"], 7)
        branch, root, anonymous = result["references"]
        self.assertEqual([(d["handle"], d["managed_network_branch"], d["protocol_class"])
                          for d in branch["driver_records"]], [(2, 2, "ManagedNetwork"), (3, 2, None),
                                                               (4, 4, "ManagedNetwork")])
        self.assertEqual([d["managed_network_branch"] for d in root["driver_records"]], [None, None])
        self.assertEqual(anonymous["driver_records"], [])
        self.assertFalse(result["transmitters_identified"] or result["prior_work_retired"] or
                         result["close_authorized"] or result["disconnect_authorized"])
        rows[0]["management_agent"] = False
        with self.assertRaisesRegex(ValueError, "inconsistent SNP"):
            reference_roles(self.obs)

    def test_conflicting_origin_or_protocol(self):
        for change in (dict(interfaces=2), dict(network_entries=2), dict(path_entries=1),
                       dict(close_authorized=True), dict(network_image_opens=0)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                network_clients(dict(self.clients, origin=dict(self.clients["origin"], **change)))
        for i in (0, 1, 2, 3):
            edge = self.clients["tree"]["edges"][i]
            original = edge["protocol_class"]
            edge["protocol_class"] = None
            with self.subTest(index=i), self.assertRaises(ValueError):
                network_clients(self.clients)
            edge["protocol_class"] = original

    def test_reject_changed_state_and_unwitnessed_retirement(self):
        for key, change in (("census", dict(prior_work_drained=True)),
                            ("fence", dict(checked_us=[5, 11, 12, 13])),
                            ("fence", dict(engine_idle_proven=True)),
                            ("drain_check", dict(drain_completion_observed=True))):
            with self.subTest(change=change), self.assertRaises(ValueError):
                transmit({**self.obs, key: {**self.obs[key], **change}})
        self.obs["census"]["phases"][1]["devices"][CARD]["pending"][1] = 2
        with self.assertRaises(ValueError):
            transmit(self.obs)
