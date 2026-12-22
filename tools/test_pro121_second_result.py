import unittest

from pro121_early_result import ORIGINS, SHORT, verify_phase
from pro121_second_result import parse


def receipt(delay=0):
    lines=['KVM deadline fixture','caps 1 2 0','timeout recovered','tick 145 1440000 50']
    gen=3
    for i in range(130):
        case,order=divmod(i%65,5)
        shift=(order+case)%5
        lead=200*(shift if i<65 else 4-shift)
        target,left=SHORT[case]
        start=50000+i*10000
        origin=start-(target-left)
        due=start+left-lead
        ran=due+150
        a=ran-origin
        b=a+10
        first=verify_phase(case,a,b)
        row=[i,gen,start,due,due+50,due+100,ran,i+5,i+5,lead,a,b,*first]
        gen+=1
        extra=[0]*10
        if first[-1]==2:
            at=origin+b+1
            opening=origin+target-250+ORIGINS[case][1]+1
            alarm=opening>at+300
            second=target+delay
            extra=[2 if alarm else 3,at,opening if alarm else 0,gen if alarm else 0,
                   origin+second,second,second+10,*verify_phase(case,second,second+10)]
            gen+=int(alarm)
        lines.append('sample '+' '.join(map(str,row+extra)))
    return lines+['PASS restored']


class Second(unittest.TestCase):
    def test_both_waits(self):
        for group in parse('\n'.join(receipt())).values():
            self.assertEqual(group[600]['yielded'],13)
            self.assertEqual(group[800]['rearmed'],13)
            self.assertEqual(group[0]['first'],8)
            self.assertEqual(group[0]['early'],0)
            for c in (group[k] for k in (200,400,600,800)):
                self.assertEqual(c['first']+c['recovered'],13)

    def test_no_deadline_extension(self):
        for group in parse('\n'.join(receipt(3000))).values():
            for lead in (600,800):
                self.assertEqual(group[lead]['recovered'],0)
                self.assertEqual(group[lead]['late'],13)
                self.assertEqual(group[lead]['stale'],13)

    def test_expiry_before_second_wait(self):
        rows=receipt()
        fields=rows[7].split()
        # Case zero, 600 us lead. The initial reading was early but
        # preemption consumes the budget before a retry can be armed.
        origin=int(fields[3])-SHORT[0][0]+SHORT[0][1]
        fields[16:]=list(map(str,[1,origin+3500]+[0]*8))
        rows[7]=' '.join(fields)
        c=parse('\n'.join(rows))['idle'][600]
        self.assertEqual((c['expired'],c['recovered']),(1,12))
        fields[16]='3'
        rows[7]=' '.join(fields)
        with self.assertRaises(ValueError):
            parse('\n'.join(rows))

    def test_reject_bad_records(self):
        original=receipt()
        for i,k in ((4,16),(7,16),(7,20),(7,23),(8,18),(8,19),(9,2)):
            rows=original.copy()
            fields=rows[i].split()
            fields[k]=str(int(fields[k])+1)
            rows[i]=' '.join(fields)
            with self.assertRaises(ValueError):
                parse('\n'.join(rows))
        with self.assertRaises(ValueError):
            parse('\n'.join(original[:-2]+original[-1:]))
