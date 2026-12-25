"""A paired EFI graph is evidence of dependencies only."""
import unittest

from pro112_efi_dependencies import dependencies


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
