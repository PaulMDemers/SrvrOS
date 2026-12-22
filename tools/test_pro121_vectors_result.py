import unittest

from pro121_vectors_result import parse
from test_pro121_transit_result import fixture


def vectors():
    lines, trace = fixture()
    for i in range(12):
        mode = i % 6
        row = list(map(int, lines[5+i].split()[1:]))
        if mode:
            row[2] -= 1500
        row[9] = (9, 0, 2, 10, 10, 0)[mode]
        row[12] = row[13] = 2 if mode == 2 else 3
        row[14] = row[16] = 0
        if mode in (3, 4):
            row[11] = row[10]+25
        old, new = row[10:12]
        if mode == 5:
            old, new = new, old
        elif mode == 0:
            row[3] = old
            row[15] = new+20
        elif mode == 2:
            row[15] = 0
        lines[5+i] = 'transit '+' '.join(map(str, row+[old, new, 3 if mode == 2 else 0]))
    return lines, trace


class Vectors(unittest.TestCase):
    def test_verified(self):
        lines, trace = vectors()
        result = parse('\n'.join(lines), trace)
        self.assertEqual((result['callbacks'], result['replacements'], result['exhausted']), (34,10,6))

    def test_bad_ownership(self):
        lines, trace = vectors()
        for n, col, value in ((0,10,3),(1,27,0),(2,27,50000),(2,28,0),(3,10,2),
                              (4,14,2),(5,26,0),(6,15,22),(8,16,1),(9,17,1)):
            row = lines[n+5].split()
            row[col] = str(value)
            with self.subTest(n=n, col=col), self.assertRaises(ValueError):
                parse('\n'.join(lines[:n+5]+[' '.join(row)]+lines[n+6:]), trace)
        with self.assertRaises(ValueError):
            parse('\n'.join(lines), trace.replace('vector: 17', 'vector: 16', 1))
