import unittest
from pro112_handoff import observations


class Handoff(unittest.TestCase):
    def test_order_and_values(self):
        row = ("pro112-handoff: phase={} ok=1 rp=0x000000000010000e link=0x0000000070110043 "
               "command=0x0000000008100006 device=0x0000000000123c10 ep_link=0x0000000010110143 "
               "final=0x000000000011000e cfg_writes=0 attach=0")
        text = "\n".join(["irq: pic masked", row.format(0), "pmm: frames total=10",
                          "acpi: mcfg allocations=1", row.format(1),
                          "ecam-boot-progress: checked PCI window adopted", "pro112-aer: after=0 bus=0 ..."])
        first, second = observations(text)
        self.assertEqual(first, second)
        self.assertNotEqual(first["rp"], first["final"])
        for old, new in (("phase=1", "phase=0"), ("ok=1", "ok=0"), ("attach=0", "attach=1"),
                         ("cfg_writes=0", "cfg_writes=1"), ("00123c10", "ffffffff"),
                         ("pmm:", "late:"), (row.format(1), ""), ("70110043", "00110043")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                observations(text.replace(old, new, 1))
