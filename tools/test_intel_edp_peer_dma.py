import unittest

from hardware_boot import EDP_CONFIGS, limine_config
from intel_edp_peer_dma import HEX, KEYS, ROW, checkpoint, recipe, result


def receipt(**changes):
    values = dict.fromkeys(KEYS, 0)
    values.update(v=1, stage=10, complete=1, acquired=1, released=1, pci_state=3, pci_writes=4,
                  stopped=0x204, remap_state=3, remap_stage=5, remap_writes=13, proof_checks=4,
                  root=0x8afa8000, table=0x809000, begin=1000, end=8500, before=0xb583d3ad,
                  after=0xb583d3ad, xhci_status=1, xhci_legacy=1)
    values.update(changes)
    return ROW + ' ' + ' '.join(f'{k}={hex(v) if k in HEX else v}' for k, v in values.items())


class PeerBootTest(unittest.TestCase):
    def test_complete_only_with_exact_state_and_no_ggtt_store(self):
        terminal = 'laptop-capture: completed=yes\n'
        record = result(receipt() + '\n' + terminal)
        self.assertTrue(record['diagnostic_complete'])
        self.assertFalse(record['native_complete'])
        for changes in (
            dict(pci_state=5), dict(pci_writes=3), dict(stopped=0x205), dict(remap_state=5),
            dict(remap_writes=12), dict(proof_checks=3), dict(after=0x123), dict(ggtt_writes=1),
            dict(table=0x809001), dict(xhci_status=0x801), dict(xhci_legacy=0x10001),
            dict(begin=8500), dict(end=101001), dict(released=0), dict(alias_reason=1),
        ):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                result(receipt(**changes) + '\n' + terminal)

    def test_vm_refusal_and_pre_driver_receipt_in_both_snapshots(self):
        config = limine_config('a' * 16, EDP_CONFIGS[-1] + 'peer-dma-laptop-probe-37d8c5d0-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        committed = recipe(command)
        self.assertEqual(committed, {'volume': '37d8c5d0', 'release': 'a' * 16})
        with self.assertRaises(ValueError):
            recipe(command + ' srvros.intel-edp-cycle=on')
        row = receipt(**(dict.fromkeys(KEYS, 0) | dict(v=1, stage=1)))
        pre = row + '\nlaptop-capture: boot options=' + command + '\n'
        terminal = pre + 'laptop-capture: completed=NO\n'
        self.assertTrue(checkpoint(pre, terminal, native=False))
        self.assertFalse(result(terminal, native=False)['diagnostic_complete'])
        for broken in (terminal.replace('stage=1', 'stage=2'), terminal + row, terminal.replace(row, '')):
            with self.subTest(broken=broken), self.assertRaises(ValueError):
                checkpoint(pre, broken, native=False)


if __name__ == '__main__':
    unittest.main()
