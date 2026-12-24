"""Deterministic geometry, order and receipt tests. No host timings."""
import unittest

from pro121_damage import STEPS, coverage, fixture
from pro121_damage_trial import damage
from pro121_shapes import CASES, LEVELS, START, TABLE, TOTAL, regions, render
from pro121_shapes_trial import HEADER, VERSION, boot, shapes, compare
from test_pro121_cache_trial import example
from test_pro121_publish import records


def rows(start, spacing=100):
    # Recompute both unions across the entire schedule, including switches.
    groups = fixture()*2
    hybrid = [False]*STEPS+[True]*STEPS
    for r in range(6):
        case = 7*r
        for j in range(40):
            for policy in (j%2 == 1, j%2 == 0):
                groups.extend((regions(case), ()))
                hybrid.extend((policy, policy))
            case = (case+13) % 40
    groups.extend(fixture()[-2:])
    hybrid.extend([False]*2)
    result = [HEADER]
    for i, (lines, tiles, checks, full) in enumerate(coverage(groups)):
        route = 1+full if hybrid[i] else 0
        copied = lines if route else tiles*64
        update = 22 if not route else 20 if i < START or lines < 243200 else 24
        result.append(f'p121d: {i},{i%2},{route},{copied},{tiles},{checks},{start+i*spacing},5,{update},90')
    return result


class Shapes(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = rows(110)
        cls.log = example().replace('begin=110 end=150', 'begin=230000 end=230040').replace(
            'pro121-cache: result=', '\n'.join(cls.rows+records(51))+'\npro121-cache: result=')
        cls.data = shapes(cls.log)

    def test_workload(self):
        self.assertEqual(render(), TABLE.read_text())
        for case in range(CASES):
            rects = regions(case)
            self.assertEqual(len(rects), 1 if case%4 < 2 else 8)
            self.assertEqual(sum(w*h for x, y, w, h in rects), 25600*LEVELS[case//4])
            self.assertEqual(list(coverage([rects]))[0][0], 1600*LEVELS[case//4])
        self.assertIn('srvros.pro121-select=shapes', boot.limine_config('1'*16, VERSION))

    def test_balance(self):
        self.assertEqual(len(self.data['measurements']), TOTAL)
        self.assertEqual(self.data['summary']['recorded']['saved_us'], 1250)
        self.assertEqual(self.data['summary']['recorded']['copied_bytes_saved'], 191602304)
        self.assertEqual(self.data['summary']['fragmented']['count'], 145)
        self.assertFalse(self.data['flip_allowed'] or self.data['grants'] or self.data['device_readbacks'])
        result = self.data['matched']
        self.assertFalse(result['policy_changed'])
        for name, levels in result['by_shape'].items():
            self.assertEqual(result['candidate_whole_from_pct'][name], 95)
            for row in levels:
                self.assertEqual([p['first'] for p in row['pairs']].count('tiles'), 3)
                self.assertEqual(len(row['pairs']), 6)
            self.assertEqual(levels[-1]['result'], 'already_whole' if name in ('rows','columns') else 'tiles')

    def test_order_effect(self):
        samples = [dict(row) for row in self.data['measurements']]
        # One order alone favors whole tiles at the highest partial level.
        for pair in self.data['matched']['by_shape']['rows'][-2]['pairs']:
            if pair['first'] == 'tiles':
                samples[pair['step']]['update_us'] += 30
        result = compare(samples)
        self.assertEqual(result['by_shape']['rows'][-2]['result'], 'mixed')
        self.assertIsNone(result['candidate_whole_from_pct']['rows'])
        self.assertEqual(result['candidate_whole_from_pct']['columns'], 95)

    def test_refusal(self):
        with self.assertRaises(ValueError):
            damage(self.log)
        for index, field, value in ((0, 2, '2'), (STEPS, 2, '0'), (START, 1, '1'),
                                    (START+1, 3, '1234'), (START+2, 2, '0'), (START+3, 6, '0'),
                                    (TOTAL-2, 9, '250001'), (TOTAL-1, 8, '91')):
            line = self.rows[index+1]
            fields = line.split(',')
            fields[field] = value
            with self.assertRaises(ValueError):
                shapes(self.log.replace(line, ','.join(fields)))
        for wrong in (self.log.replace('rounds=6','rounds=5'), self.log.replace(self.rows[-1], ''),
                      self.log+'\n'+self.rows[1]):
            with self.assertRaises(ValueError):
                shapes(wrong)


if __name__ == '__main__':
    unittest.main()
