import unittest
from pro121_burst_trace import END, measure, score


def row(i, line, duration):
    t = 20000*(i+1)
    pre = (line-987) % 1646
    post = (line+round(duration*537/5440)) % 1646
    return [i,t,pre,t+1,t+10000,line,t+10001,t+10001+duration,
            t+10002+duration,t+10002+duration,post,t+10003+duration,1,1]


def fixture(vm=False):
    rows = ['pro121-cycle: Help rendered, waiting 15 seconds']
    for i in range(128):
        r = row(i, 1090, 2000 if i>=64 else 0)
        if vm:
            r[2]=r[5]=r[10]=-1
        rows.append('pro121-burst: '+' '.join(map(str,r)))
    return '\n'.join(rows+[END,'pro121-cycle: requesting normal exit ready=1 dwell_us=15000000',
        'deskd: exited frames=3 ok','pro121-cycle: desktop_returned=1 status=0 safe=1',
        'pro121-power: quiesced=1','pro121-cycle: saving diagnostics desktop_ok=1 cleanup_ok=1'])


class Trace(unittest.TestCase):
    def test_boundaries(self):
        r = score([row(1,l,2400) for l in (1089,1090,1156,1157,0,1645)])
        self.assertEqual((r['rejected'],r['sampled_in_window'],r['in_window_before_deadline']), (0,2,2))
        self.assertEqual(score([row(2,1090,9100)])['in_window_before_deadline'],0)

    def test_sequence(self):
        t = fixture()
        self.assertEqual(measure(t)['combined']['sampled_in_window'],64)
        for bad in (t.replace(END,''),t.replace('burst: 1 ','burst: 2 '),
                    t.replace(' 1090 ',' 1646 '),t.replace(' 1090 ',' 1100 '),
                    t.replace(' 1090 ',' -1 '),t.replace(' 1 1\n',' 1 0\n')):
            with self.assertRaises(ValueError):
                measure(bad)

    def test_native_replay(self):
        data = [row(64+i, line, 1042) for i, line in enumerate((1089,1090,1645,0,156,157))]
        result = score(data)
        self.assertEqual(result['retrospective'], dict(budget_us=1045, first=1090,
                         lines=713, width_us=7222.94, hits=4, prospective=False))
        self.assertEqual(result['sampled_in_window'], 1)
        self.assertIsNone(measure(fixture(True),vm=True)['combined']['retrospective'])

    def test_vm(self):
        self.assertEqual(measure(fixture(True),vm=True)['combined']['rejected'],64)
        with self.assertRaises(ValueError):
            measure(fixture(),vm=True)
        with self.assertRaises(ValueError):
            measure(fixture(True))
