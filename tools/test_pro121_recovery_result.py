import unittest

from pro121_recovery_result import parse
from test_pro121_deadline_result import fixture


def receipt():
    rows = fixture()
    for index in range(4, len(rows)-1):
        fields = rows[index].split()
        fields[2] = str(int(fields[2])+15)
        fields[3:8] = [str(int(x)+60000) for x in fields[3:8]]
        fields[8:] = [str(int(x)+6) for x in fields[8:]]
        rows[index] = ' '.join(fields)
    rows[3] = 'tick 29 280000 92'
    for n, reason in enumerate([3, 9, 8, 8, 8, 7, 0, 0], 1):
        start = n*9000
        stop = start+(200 if n in (6, 7) else 2600)
        edge = int(n in (5, 8))
        rows.insert(n+2, f'recover {n} {start} {stop} {2*n} {reason} {edge} '
                         f'{2*n+1} {stop+4100} {stop+4200} {edge}')
    return rows


class Recovery(unittest.TestCase):
    def test_resume(self):
        result = parse('\n'.join(receipt()))
        self.assertEqual(result['stale_edges'], 2)
        self.assertEqual(result['loaded']['count'], 37)

    def test_bad_recovery(self):
        rows = receipt()
        for row, field, wrong in ((3, 1, 2), (3, 3, 9001), (4, 4, 3), (4, 5, 8),
                                  (7, 6, 0), (7, 7, 10), (7, 8, 48000), (7, 9, 51000),
                                  (10, 10, 0), (12, 2, 3), (12, 3, 70000)):
            with self.subTest(row=row, field=field), self.assertRaises(ValueError):
                fields = rows[row].split()
                fields[field] = str(wrong)
                parse('\n'.join(rows[:row]+[' '.join(fields)]+rows[row+1:]))
        with self.assertRaises(ValueError):
            parse('\n'.join(rows[:10]+rows[11:]))
