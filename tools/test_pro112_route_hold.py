import copy
import subprocess
import unittest

from pro112_route_hold import CARD, MESSAGES, PORT, SMBUS, compare, receipts


class RouteHold(unittest.TestCase):
    def test_shared_line(self):
        nodes = {f"0000:06:{n:02x}.0": dict(irq=0, command=0) for n in range(17)}
        nodes["0000:00:14.0"] = nodes["0000:04:00.0"] = dict(irq=0, command=6)
        nodes[PORT] = dict(irq=28, identity="8680148c", command=0x407)
        nodes[CARD] = dict(irq=18, identity="e414a043", command=6, pin=1, parent=PORT)
        nodes[SMBUS] = dict(irq=18, identity="8680228c", command=3, pin=3)
        first = dict(devices=nodes, group=[CARD], domain="DMA-FQ",
                     interrupt=["IR-IO-APIC", "18", "level", "i801_smbus"])
        self.assertFalse(compare(first, first, MESSAGES)["srvros_isolation_proven"])
        for key in MESSAGES:
            with self.assertRaises(ValueError):
                compare(first, first, [m for m in MESSAGES if m != key])
        for field, value in (("pin", 2), ("irq", 0), ("identity", "deadbeef")):
            for node in (CARD, SMBUS):
                changed = copy.deepcopy(first)
                changed["devices"][node][field] = value
                with self.assertRaises(ValueError):
                    compare(first, changed, MESSAGES)
                with self.assertRaises(ValueError):
                    compare(changed, changed, MESSAGES)

    def test_route_receipts(self):
        fence = subprocess.check_output(["build/tests/pro112-fence", "normal"], text=True).splitlines()
        route = [f"pro112-route: phase={i} gsi=18 masked=1 msi=0 rp_msi=0 denied=0" for i in range(4)]
        fence[4] = fence[4].replace("us=20004", "us=30000")
        prefix = ["irq: pic masked", "acpi: ioapic id=2 addr=0x00000000fec00000 gsi_base=0",
                  "ioapic: id=2 max_redir=23 phys=0x00000000fec00000 gsi_base=0",
                  "ioapic: irq=4 gsi=4 vector=36 flags=0x0000000000000000", fence[0],
                  route[0], route[1], fence[1], route[2], fence[2], fence[3],
                  "xhci: firmware handoff=OS-owned", "irq: enabling interrupts",
                  "workspace-log: snapshot=boot.log monotonic_us=25000 total_before=30000 tail_limit=262144"]
        rows = [*prefix, "workspace-log: durable snapshot=boot.log monotonic_us=25000", route[3], *fence[4:]]
        boot = "\n".join(prefix)
        report = receipts(boot, "\n".join(rows))
        self.assertEqual((report["hold_to_exit_us"], report["boot_snapshot_us"]), (9997, 25000))
        for bad in (20003, 30000):
            with self.assertRaises(ValueError):
                receipts(boot.replace("25000", str(bad)), "\n".join(rows).replace("25000", str(bad)))
        with self.assertRaises(ValueError):
            receipts(boot, "\n".join(rows[:12] + ["ioapic: irq=9 gsi=18 vector=41"] + rows[12:]))
        self.assertFalse(report["continuous_irq_proven"] or report["continuous_dma_proven"])
        for i, row in enumerate(rows):
            for replacement in ([], [row, row], [row + "x"]):
                with self.subTest(i=i), self.assertRaises(ValueError):
                    receipts(boot, "\n".join(rows[:i]+replacement+rows[i+1:]))
        with self.assertRaises(ValueError):
            receipts(boot.replace("msi=0", "msi=1"), "\n".join(rows))
