import unittest

from pro121_transit_result import parse


def fixture():
    lines = ['KVM deadline fixture', 'caps 1 2 0', 'timeout recovered',
             f'aux {1<<49} 0', 'tick 30 290000 12']
    trace = []

    def write(reg, value):
        trace.append(f'hpet_ram_write enter hpet_ram_writel at 0x{reg:x} = 0x{value:x}')

    def edge(pin):
        trace.append(f'ioapic_set_irq vector: {pin} level: 1')

    write(0x10, 1)
    write(0x120, 0x2200)
    for i in range(12):
        mode = i % 6
        a = 20000*i+5000
        old = 3*i+3
        cancel = a+700
        armed = a+950
        relay = a+[0, 5100, 6100, 3900, 6100, 11100][mode] if mode else 0
        due = a+[3100, 11100, 3900, 6100, 3900, 5100][mode]
        first = a+[600, 5200, 7000, 7000, 7000, 5200][mode]
        second = {0:a+3500, 1:a+11200, 5:a+11200}.get(mode, 0)
        irq = a+[3300, 11300, 7100, 7100, 7100, 5300][mode]
        calls = 3 if second else 2
        clean = a+15500
        overlap = [3, 0, 2, 2, 2, 0][mode]
        fields = [i, old, a, cancel, int(not mode), relay, old+1, due, armed, overlap,
                  first, second, calls, calls, old+1, irq, calls-2, old+2, clean, clean+100,
                  i if i >= 6 else 0, a, relay, due, clean]
        lines.append('transit '+' '.join(map(str, fields)))
        write(0x108, a)
        write(0x100, 0x2004)
        edge(16)
        if relay:
            write(0x128, relay)
            write(0x120, 0x2204)
        write(0x100, 0x2000)
        write(0x108, due)
        write(0x100, 0x2004)
        if 0 < relay < due:
            edge(17)
        edge(16)
        if due < relay < irq:
            edge(17)
        write(0x100, 0x2000)
        if relay > irq:
            edge(17)
        write(0x120, 0x2200)
        write(0x108, clean)
        write(0x100, 0x2004)
        edge(16)
        write(0x100, 0x2000)
    write(0x128, 0)
    write(0x120, 1<<49)
    write(0x100, 0x2000)
    write(0x10, 0)
    return lines+['PASS restored'], '\n'.join(trace)


class Transit(unittest.TestCase):
    def test_verified(self):
        lines, trace = fixture()
        result = parse('\n'.join(lines), trace)
        self.assertEqual(result['callbacks'], 30)
        self.assertEqual(result['merged'], 4)

    def test_guest(self):
        lines, trace = fixture()
        for n, column in ((0, 5), (0, 10), (1, 11), (2, 15), (3, 13), (4, 14),
                          (5, 12), (6, 21), (7, 7), (8, 18), (9, 23), (10, 24), (11, 20)):
            row = lines[n+5].split()
            row[column] = '0'
            with self.subTest(n=n), self.assertRaises(ValueError):
                parse('\n'.join(lines[:n+5]+[' '.join(row)]+lines[n+6:]), trace)

    def test_pin_order_and_restore(self):
        lines, trace = fixture()
        old = 'ioapic_set_irq vector: 17 level: 1'
        new = old.replace('17', '16')
        for bad in (trace.replace(old, '', 1), trace.replace(old, new, 1),
                    trace.replace(old+'\n'+new, new+'\n'+old, 1),
                    trace.replace('0x120 = 0x2000000000000', '0x120 = 0x2204'),
                    trace.replace('0x108 = 0x1388', '0x108 = 0x1389')):
            with self.assertRaises(ValueError):
                parse('\n'.join(lines), bad)
