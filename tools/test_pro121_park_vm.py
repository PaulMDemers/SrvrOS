"""Negative controls for the independent four-CPU halt witness."""
import unittest

from pro121_park_vm import check_regs


class ParkWitness(unittest.TestCase):
    locations = (0x101, 0x202, 0x10000, 0x91c0)

    def snapshot(self):
        bsp, ap, slots, stride = self.locations
        text = f'CPU#0\nRIP={bsp:x} RFL=46 CPL=0 HLT=1\n'
        for i in range(1, 4):
            base = slots + i * stride
            text += (f'CPU#{i}\nRIP={ap:x} RFL=46 CPL=0 HLT=1\n'
                     f'R12={base:x} R13=20 R14=ffffffffffffffff RSP={base+0x5190:x}\n'
                     f'GDT={base+0x100:x} IDT={base+0x190:x}\n'
                     f'TR =0018 {base+0x128:x} 00000067\n')
        return text

    def test_refuse_incomplete_or_crossed_evidence(self):
        text = self.snapshot()
        check_regs(text, 'pro121-vm-park', self.locations)
        for old, new in [('CPU#2','CPU#1'), ('RFL=46','RFL=246'), ('HLT=1','HLT=0'),
                         ('RIP=101','RIP=202'), ('RIP=202','RIP=101'), ('CPL=0','CPL=3'),
                         ('R12=191c0','R12=22380'), ('R13=20','R13=1f'),
                         ('R14=ffffffffffffffff','R14=20'), ('RSP=1e350','RSP=1e340'),
                         ('TR =0018','TR =0038'), ('GDT=192c0','GDT=0'), ('IDT=19350','IDT=0')]:
            with self.subTest(field=old):
                self.assertIn(old, text)
                with self.assertRaises(ValueError):
                    check_regs(text.replace(old,new,1), 'pro121-vm-park', self.locations)
        with self.assertRaises(ValueError):
            check_regs(text.split('CPU#3')[0], 'pro121-vm-park', self.locations)
