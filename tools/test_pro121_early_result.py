import unittest

from pro121_dispatch import offset
from pro121_early_result import ORIGINS, SHORT, parse, verify_phase


def receipt():
    lines = ['KVM deadline fixture','caps 1 2 0','timeout recovered','tick 40 390000 15']
    start = 50000
    for n in range(130):
        case, step = divmod(n%65,5)
        target,left = SHORT[case]
        order = (case+step)%5
        lead = 200*(order if n<65 else 4-order)
        due = start+left-lead
        begin = target-lead+300
        end = begin+10
        row = (n,n+3,start,due,due+100,due+200,due+300,start//10000,(due+300)//10000,
               lead,begin,end,*verify_phase(case,begin,end))
        lines.append('sample '+' '.join(map(str,row)))
        start = due+320
    return lines+['PASS restored']


class Early(unittest.TestCase):
    def test_frozen(self):
        for i,((line,_,replace),(target,_)) in enumerate(zip(ORIGINS,SHORT,strict=True)):
            self.assertEqual(offset(line),target)
            self.assertEqual(verify_phase(i,target,target+10)[2],0)
            self.assertEqual(verify_phase(i,target-400,target-390)[2],2)
            self.assertTrue(verify_phase(i,target,target+51)[2]&4)
            self.assertTrue(verify_phase(i,replace-1,replace)[2]&8)
            self.assertTrue(verify_phase(i,3499,3501)[2]&1)
            self.assertTrue(verify_phase(i,target-250,target-245)[2]&2)

    def test_independent_check(self):
        lines=receipt()
        results=parse('\n'.join(lines))
        for group in results.values():
            self.assertEqual(group[400]['fit'],13)
            self.assertEqual(group[800]['phase'],13)
        for k in (1,2,4,10,13,14,15):
            row=lines[4].split()
            row[k]=str(int(row[k])+1)
            with self.assertRaises(ValueError):
                parse('\n'.join(lines[:4]+[' '.join(row)]+lines[5:]))
        with self.assertRaises(ValueError):
            parse('\n'.join(lines[:-1]))
