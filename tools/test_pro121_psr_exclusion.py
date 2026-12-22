import unittest

from pro121_psr_exclusion import TARGETS, check_table, classify, inventory, pci_profile, root_windows


class RangeAudit(unittest.TestCase):
    def test_edges(self):
        for space, (base, span) in TARGETS.items():
            for delta in range(-8, span + 2):
                for size in (1, 2, 4, 8):
                    expected = 'overlap' if delta < span and delta + size > 0 else 'disjoint'
                    self.assertEqual(classify(space, hex(base + delta), hex(size)), expected)

    def test_unknowns(self):
        for space, width in (('SystemMemory', 64), ('SystemIO', 16)):
            for base, length in [('ASLB', '0x40'), ('0x80', 'SIZE'), ('0x00', '0x00'),
                                 (hex(2**width - 1), '0x02')]:
                self.assertEqual(classify(space, base, length), 'unresolved')

    def test_inventory(self):
        table = inventory(r'''
         // OperationRegion (SKIP, SystemMemory, 0xC0064834, 0x04)
         OperationRegion (A001, SystemMemory, 0xC0064838, 0x04)
         OperationRegion (A002, SystemIO, 0x3004, 0x04)
         OperationRegion (A003, SystemMemory, DerefOf (SSDT [0x07]), DerefOf (SSDT [0x08]))
         OperationRegion (A004, SystemIO, (SBAR << 0x05), 0x10)
         OperationRegion (A005, SystemMemory, 0x1000,
                          0x2000)
         OperationRegion (A006, SystemIO, 0x80, 0x04)
         Load (A003, HC0)
         /* Load (SKIP, HC1) */
         Store (0x00064834, Local0)
        ''')
        self.assertEqual([r['status'] for r in table['regions']],
                         ['overlap'] * 2 + ['unresolved'] * 3 + ['disjoint'])
        self.assertEqual(table['loads'], 1)
        self.assertEqual(table['source_literals'], ['0xC0064838', '0x00064834'])

    def test_bridge_windows(self):
        blocks = [f"""00:1c.{n} PCI bridge [0604]
        I/O behind bridge: 2000-2fff
        Memory behind bridge: c0064000-c0064fff
        Prefetchable memory behind bridge: [disabled]""" for n in (0, 1, 2, 4, 5)]
        ports = root_windows('\n\n'.join(blocks))
        for port in ports.values():
            self.assertEqual(port['I/O']['status'], 'disjoint')
            self.assertEqual(port['Memory']['status'], 'overlap')
            self.assertEqual(port['Prefetchable memory']['status'], 'disabled')
        for bad in (blocks[1:], blocks + blocks[:1]):
            with self.assertRaises(ValueError):
                root_windows('\n\n'.join(bad))

    def test_table_and_resource_binding(self):
        data = bytearray(b'SSDT' + bytes(32))
        data[4] = len(data)
        data[9] = -sum(data) % 256
        check_table('SSDT1', data)
        data[-1] ^= 1
        with self.assertRaises(ValueError):
            check_table('SSDT1', data)
        gpu = """00:02.0 VGA [8086:162b] (rev 09)
        Subsystem: Apple [106b:013f]
        Control: I/O+ Mem+
        Region 0: Memory at c0000000 (64-bit, non-prefetchable) [size=16M]
        Region 4: I/O ports at 3000 [size=64]"""
        pci_profile(gpu)
        for changed in ('3000', '162b', 'c0000000', 'I/O+'):
            with self.assertRaises(ValueError):
                pci_profile(gpu.replace(changed, 'other'))


if __name__ == '__main__':
    unittest.main()
