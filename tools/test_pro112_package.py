import unittest
from pro112_package import compare_package


def snapshot(i):
    return (f'pro112-pkg: phase={i} count=1 cfg=1029 irtl3=1 irtl6=2 irtl7=3\n'
            f'pro112-pci: phase={i} bdf=216 id=1 class=2 state=1 command=0 flags=1 '
            f'pm={3 if not i else 0} link_cap=0 link=0 ltr_cap=0 ltr=0\n')


class PackageTest(unittest.TestCase):
    def test_comparison(self):
        linux = dict(limits=[], idle={}, devices=[
            dict(bdf=216, id=1, **{'class': 2}, state=1, read_error=False, command=0, flags=1,
                 pm=0, link_cap=0, link=0, ltr_cap=0, ltr=0, power_before='D3hot')])
        log = snapshot(0) + snapshot(1)
        row, = compare_package(log, linux)['devices']
        self.assertEqual([v['power_state'] for v in row['decoded_native']], [3, 0])
        self.assertEqual(row['linux_power_before'], 'D3hot')
        self.assertEqual(row['decoded_linux']['power_state'], 0)
        bad = log.replace('state=1', 'state=4')
        self.assertEqual(compare_package(bad, linux)['unavailable_native'], [216])
        for bad in (snapshot(0), log + snapshot(1), log.replace('count=1', 'count=2'),
                    log.replace('id=1', 'id=2', 1), log.replace('bdf=216', 'bdf=3', 1)):
            with self.assertRaises(ValueError):
                compare_package(bad, linux)
