import unittest

from pro112_opregion import HEADER, MAGIC, samples


def fixture(boxes=31, reads=13):
    lines = [HEADER]
    for n in (0, 1):
        lines.append(f'pro112-fw-sample: phase={n} reads={reads} begin={10*n+1} end={10*n+3}')
        for i, v in enumerate(MAGIC+[0x02000000, boxes]+[0]*6):
            lines.append(f'pro112-fw-word: phase={n} index={i} value={v:#018x}')
    return '\n'.join(lines)


class OpRegion(unittest.TestCase):
    def test_samples(self):
        log = fixture()
        self.assertTrue(samples(log)['matches_air_idle_fields'])
        self.assertEqual(samples(fixture(0, 7))['fields'], [None]*6)
        for old, new in [('begin=11', 'begin=2'), ('writes=0', 'writes=1'),
                         ('65746e49', '65746e48'), ('reads=13', 'reads=12'),
                         ('index=12', 'index=11'), ('0000000000000000', '0000000000000001')]:
            with self.assertRaises(ValueError):
                samples(log.replace(old, new, 1))
