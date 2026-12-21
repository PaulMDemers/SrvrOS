import unittest
from unittest.mock import patch

from pro112_inherited import CARD, RELEASES, RP, compare, completion, inventory


class Inherited(unittest.TestCase):
    def test_inventory(self):
        lines = [f"pro112-wlan: pass={p} bus=2 offset={4*i:#018x} value=0x1"
                 for p in (1, 2) for i in range(35)]
        self.assertEqual(inventory("\n".join(lines))[CARD, 4], 1)
        for last in ([], [lines[-2]], [lines[-1]+"0"], lines[-2:]):
            with self.assertRaises(ValueError):
                inventory("\n".join(lines[:-1]+last))

    @staticmethod
    def capture(n, index, kind):
        run = dict(prior_boot_id=n, qualification_manifest_sha256=str(index))
        fence = dict(command_before="0x0006", command_after="0x0402", writes=1,
                     held_until_exit_check=True, checked_us=[1, 2, 20002, 20003], polls=1)
        return run, str(n), {RP: 0x10000e if kind == "poweroff" else 0x11000e,
                            (CARD, 4): 0x08100006}, {"ue": "0x8000"}, fence, None

    def test_completion_limits(self):
        fence = self.capture(0, 0, "reboot")[4]
        for wrapper in (None, dict(mmio_writes=0, wrapper_loads=10)):
            result = completion(fence, wrapper)
            self.assertTrue(result["command_effect_seen"])
            self.assertFalse(result["posted_drain_proven"] or result["wrapper_write_effect_seen"]
                             or result["same_bit_recurrence_excluded"])
        for change in (dict(polls=0), dict(command_after="0x0006"), dict(writes=2),
                       dict(held_until_exit_check=False), dict(checked_us=[1, 3, 20002, 20003])):
            with self.assertRaises(ValueError):
                completion({**fence, **change}, None)
        with self.assertRaises(ValueError):
            completion(fence, dict(mmio_writes=1, wrapper_loads=10))

    def replay(self, edit):
        def sample(n, index, kind):
            data = self.capture(n, index, kind)
            if n == 9:
                edit(data)
            return data
        with patch("pro112_inherited.sample", sample):
            return compare(range(2*len(RELEASES)))

    def test_correlation_measured_independently(self):
        report = self.replay(lambda row: row[2].update({RP: 0x11000e}))
        self.assertEqual(report["ced_after_poweroff"], 1)
        self.assertEqual(report["ced_after_reboot"], 6)

    def test_pair_guards(self):
        for edit in (lambda row: row[0].update(prior_boot_id=0),
                     lambda row: row[0].update(qualification_manifest_sha256="other"),
                     lambda row: row[2].update({(CARD, 4): 0x0402}),
                     lambda row: row[3].update(ue="0x0")):
            with self.assertRaises(ValueError):
                self.replay(edit)
        with self.assertRaises(ValueError):
            compare([])
