"""Paired comparison of one and two observations in the Q35 timing guest."""
from collections import Counter
import json
from pathlib import Path
import sys

from pro121_early_result import ORIGINS, SHORT, parse as first_pass, verify_phase


def parse(text):
    lines = text.splitlines()
    original = lines[:4]
    groups = {}
    extra = last = 0
    for n, record in enumerate(lines[4:-1]):
        row = record.split()
        if len(row)!=26 or n>=130:
            raise ValueError('invalid paired receipt')
        fields = list(map(int,row[1:]))
        i,gen,start,_,_,_,_,_,_,lead,_,end,low,_,flags = fields[:15]
        if gen!=n+3+extra or start<last:
            raise ValueError('overlap or timer generation mismatch')
        # Normalize only the already verified timer sequence for the
        # original independent timing and first-phase verifier.
        original.append(' '.join(row[:2]+[str(n+3)]+row[3:16]))
        target,remaining = SHORT[n%65//5]
        entry = target-remaining
        origin = start-entry
        last = origin+end
        c = groups.setdefault('idle' if n<65 else 'loaded',{}).setdefault(lead,Counter())
        c.update(total=1,first=int(flags==0),first_late=flags&1,
                 first_uncertain=(flags>>2)&1,first_stale=flags>>3)
        mode,at,alarm,token,resume,a,b,lo,hi,bits = fields[15:]
        if flags!=2 or low>=1090:
            if any(fields[15:]):
                raise ValueError('retry forbidden')
            continue
        case = n%65//5
        _,width,replaced = ORIGINS[case]
        if at<last:
            raise ValueError('retry before original observation')
        last = at
        c['early']+=1
        if at-origin>=min(3500,replaced):
            if mode!=1 or any(fields[17:]):
                raise ValueError('expired retry')
            c['expired']+=1
            continue
        opening = origin+target-250+width+1
        if opening>at+300:
            if mode!=2 or alarm!=opening or token!=gen+1 or resume<alarm:
                raise ValueError('wrong rearm')
            extra+=1
            c['rearmed']+=1
        elif mode!=3 or alarm or token:
            raise ValueError('wrong short wait')
        else:
            c['yielded']+=1
        if not at<=resume<=origin+a or (lo,hi,bits)!=verify_phase(case,a,b):
            raise ValueError('stale or forged second sample')
        last = origin+b
        c.update(recovered=int(bits==0),late=bits&1,phase=(bits>>1)&1,
                 uncertain=(bits>>2)&1,stale=bits>>3)
    first_pass('\n'.join(original+lines[-1:]))
    return groups


if __name__=='__main__':
    total = {}
    for path in sys.argv[1:]:
        for group,results in parse(Path(path).read_text()).items():
            for lead,counts in results.items():
                total.setdefault(group,{}).setdefault(lead,Counter()).update(counts)
    print(json.dumps(total,sort_keys=True))
