import unittest

from pro121_early_result import SHORT, verify_phase
from pro121_frame_stream_result import parse


def fixture(extra_miss=False):
    lines = ['KVM deadline fixture', 'caps 1 2 0', 'timeout recovered', 'tick 55 540000 65']
    epoch = 2
    start = 50000
    for i in range(130):
        n = i % 65
        case, step = divmod(n, 5)
        order = (step+case) % 5
        lead = 200*(order if i < 65 else 4-order)
        target, left = SHORT[case]
        image = 1001+i
        pending = int(n in (21, 31))
        release = 0
        reason = {0:3, 10:8, 20:8, 30:0}.get(n, 0)
        if extra_miss and n == 40:
            reason = 9
        epoch += reason != 3
        if reason or n == 30:
            due = start+(left-lead if n == 40 else 1500)
            token = irq = ready = ran = begin = end = low = high = flags = accepted = 0
            stop = finish = start+2700
            after = start//10000
        else:
            due = start+left-lead
            token = epoch
            stop = start+100
            if pending:
                release = due+(50 if n == 21 else 1200)
            irq = max(due, release)+10
            ready = irq+20
            ran = max(ready, due+lead+100)
            after = ran//10000
            begin = ran-start+target-left
            end = begin+10
            finish = ran+10
            low, high, flags = verify_phase(case, begin, end)
            accepted = 0 if flags or pending else image
        values = (i, token, start, due, irq, ready, ran, start//10000, after, lead, begin,
                  end, low, high, flags, image, reason, epoch, stop, pending, release, accepted,
                  0, max(0, i-64), pending*token)
        lines.append('sample '+' '.join(map(str, values)))
        start = finish+10
    return lines+['PASS restored']


class FrameStream(unittest.TestCase):
    def test_stream(self):
        for miss in (False, True):
            result = parse('\n'.join(fixture(miss)))
            for group in ('idle', 'loaded'):
                self.assertEqual(result[group]['other_miss'], int(miss))
                self.assertEqual(result[group]['otherwise_fit'], 1)
                self.assertEqual(result[group]['old_edges'], 2)
                self.assertGreater(result[group]['after_fault'], 0)

    def test_reject_corruption(self):
        lines = fixture()
        for i, column, bad in ((0, 22, 1001), (10, 17, 9), (20, 18, 2),
                               (21, 20, 0), (21, 21, 0), (21, 22, 1022),
                               (21, 25, 0), (22, 25, 24), (31, 15, 0),
                               (32, 16, 1032), (65, 24, 0), (96, 5, 1)):
            row = lines[4+i].split()
            row[column] = str(bad)
            with self.subTest(i=i, column=column), self.assertRaises(ValueError):
                parse('\n'.join(lines[:4+i]+[' '.join(row)]+lines[5+i:]))
        with self.assertRaises(ValueError):
            parse('\n'.join(lines[:-1]))
