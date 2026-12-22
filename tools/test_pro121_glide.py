import unittest

from pro121_glide import END, eligible, measure
from test_pro121_burst_trace import fixture


def motion(vm=False, overrun=False):
    text = fixture()
    parts = [text.split('pro121-burst:')[0]]
    old = 128
    for i in range(96):
        x = 128+16-abs(16-((i+1)*(2,8,16)[i//32])%32)
        t = 1+i*30000
        launch = (1090,156,157,1089)[i%4]
        pre = launch-99
        cost = 9000 if overrun else 1000
        post = (launch+round(cost*537/5440))%1646
        if vm:
            pre=launch=post=-1
        end = t+1000+cost
        data = (i,old,x,t,pre,t+1,t+1000,launch,t+1001,end,end+1,end+1,post,end+2)
        parts.append('pro121-glide: '+' '.join(map(str,data)))
        old = x
    return '\n'.join(parts+[END,text[text.index('pro121-cycle: requesting'):]])


class TestGlide(unittest.TestCase):
    def test_window(self):
        self.assertEqual(sum(eligible(i) for i in range(1646)),713)
        r = measure(motion())
        self.assertEqual(r['superseded'],47)
        self.assertTrue(r['pending'])
        self.assertEqual(r['launch_gap_us']['max'],90000)
        self.assertGreater(r['modeled_margin_us']['min'],0)
        self.assertEqual([g['repeated_x'] for g in r['groups']], [0,0,1])
        self.assertLess(measure(motion(overrun=True))['modeled_margin_us']['max'],0)
        for g in r['groups']:
            self.assertEqual((g['launch_hits'],g['lost_during_compose'],g['gained']), (16,8,8))
            self.assertEqual((g['rejected'],g['late'],g['over_budget']), (0,0,0))
        for g in measure(motion(overrun=True))['groups']:
            self.assertEqual((g['late'],g['over_budget']), (16,32))

    def test_vm_and_corruption(self):
        for key in ('superseded','modeled_margin_us','launch_gap_us','last_selected_x'):
            self.assertIsNone(measure(motion(vm=True),vm=True)[key])
        with self.assertRaises(ValueError):
            measure(motion(),vm=True)
        t = motion()
        for bad in (motion(vm=True), t.replace(END,''), t.replace('0 128 130 ','0 128 132 '),
                    t.replace('glide: 1 ','glide: 2 '), t.replace(' 1090 ',' 1646 ')):
            with self.assertRaises(ValueError):
                measure(bad)
