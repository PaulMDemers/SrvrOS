import unittest
from pro112_route import DISPLAY, END, OFFSETS, WELLS, compare, route


def fixture():
    rows = []
    for n in range(2):
        rows.append(f'pro112-route: phase={n} valid=1 reads=26 begin={10*n+1} end={10*n+3}')
        for j, v in enumerate(WELLS):
            rows.append(f'pro112-route-well: phase={n} index={j} before={v:#018x} after={v:#018x}')
        for j, off in enumerate(OFFSETS):
            v = {3: 0xc0000008, 7: 0x82010006, 8: 0x98000400, 14: 0}.get(j, j)
            rows.append(f'pro112-route-word: phase={n} index={j} offset={off:#018x} value={v:#018x}')
    return '\n'.join(rows+[END, 'pro112-wells: w0=0xc0000000 w1=0x40000000 w2=0x40000000 '
                           'w3=0x40000000 ddi=0x82010006 conf=0xc0000008',
                           'pro112-plane: control=0x98000400 cursor=0', DISPLAY])


class Route(unittest.TestCase):
    def test_complete(self):
        log = fixture()
        values = route(log)
        self.assertEqual(len(values), 26)
        for i in range(26):
            lines = log.splitlines()
            lines[5+i] = lines[5+i].split('value=')[0]+'value=0x0000000088888888'
            with self.assertRaises(ValueError):
                route('\n'.join(lines))
        for a, b in [('after=0x', 'after=0x1'), ('reads=26', 'reads=25'), ('retired=526', 'retired=525'),
                     ('begin=11', 'begin=2'), ('writes=0', 'writes=1'), ('phase=1', 'phase=0'),
                     ('offset=0x0000000000070008', 'offset=0x0000000000071008')]:
            with self.assertRaises(ValueError):
                route(log.replace(a, b, 1))
        first = dict(session='a', model='MacBookPro11,2', wells=WELLS, controls=values)
        self.assertEqual(compare(first, dict(first, session='b'))['controls'], values)
        for bad in (first, dict(first, session='b', controls={})):
            with self.assertRaises(ValueError):
                compare(first, bad)
