import unittest
from pro121_dispatch import END, measure, offset
from test_pro121_glide import motion


def fixture(vm=False, lag=0):
    text = motion(vm=vm)
    records = []
    for s in text.splitlines():
        if not s.startswith('pro121-glide: '):
            continue
        n,_,_,_,_,_,query,origin,*_ = map(int,s.split()[1:])
        delay = offset(origin)
        if not delay:
            continue
        due = query+delay
        launch = due+lag
        pos = -1 if vm else (origin+round((delay+lag)*537/5440))%1646
        records.append(f'pro121-dispatch: {n} {due} {query+10} 1 {n+1} {launch} {pos} {launch+2} {n+1}')
    return text.replace('pro121-glide-end:', '\n'.join(records+[END,'pro121-glide-end:']))


class Dispatch(unittest.TestCase):
    def test_window(self):
        r = measure(fixture())
        for key in ('active','longer'):
            self.assertEqual(r[key]['usable'],24)
            self.assertEqual(r[key]['worker_entry_us']['max'],10)
            self.assertEqual(r[key]['remaining_at_entry_us'],r[key]['entry_to_resample_us'])
        self.assertFalse(r['live_allowed'])
        self.assertEqual(measure(fixture(lag=4000))['active']['usable'],0)
        self.assertEqual(measure(fixture(lag=-5))['active']['usable'],0)
        self.assertEqual(measure(fixture(lag=8000))['longer']['phase_hits'],0)

    def test_bad_evidence(self):
        t = fixture()
        row = next(s for s in t.splitlines() if s.startswith('pro121-dispatch: '))
        for n in (1,2,3,4,5,6,8,9):
            parts = row.split()
            parts[n]='-1'
            with self.assertRaises(ValueError):
                measure(t.replace(row,' '.join(parts)))
        for bad in (t.replace(END,''), t.replace(row,''), t.replace(row,row+'\n'+row)):
            with self.assertRaises(ValueError):
                measure(bad)

    def test_stale_and_invalid(self):
        t = fixture()
        row = next(s for s in t.splitlines() if s.startswith('pro121-dispatch: '))
        for n,value,key in ((9,'4','stale'),(7,'-1','invalid')):
            parts = row.split()
            parts[n]=value
            r=measure(t.replace(row,' '.join(parts)))['longer']
            self.assertEqual((r[key],r['usable']),(1,23))

    def test_vm(self):
        r = measure(fixture(vm=True),vm=True)
        self.assertEqual((r['active']['requests'],r['active']['usable']),(96,0))
        with self.assertRaises(ValueError):
            measure(fixture(vm=True))
