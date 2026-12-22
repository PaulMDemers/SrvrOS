"""Check the Pro observation worker against the original launch and image."""
import json
from pathlib import Path
import re
import sys

from pro121_burst_trace import consistent, stats
from pro121_dispatch import offset
from pro121_glide import eligible, measure as motion

END = 'pro121-coop-end: joined=1 policy=observe'


def measure(text, vm=False):
    baseline = motion(text, vm=vm)
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    raw = [s for s in body.split(END)[0].splitlines() if s.startswith('pro121-coop:')]
    launches = [list(map(int, s.split()[1:])) for s in text.splitlines() if s.startswith('pro121-glide:')]
    expected = [r for r in launches if 0 < offset(r[7]) <= 3500]
    if (not expected or len(raw) != len(expected) or text.count('pro121-coop:') != len(raw)
            or text.count('pro121-coop-end:') != 1 or END not in body or 'pro121-dispatch:' in text):
        raise ValueError('incomplete cooperative worker evidence')
    last_end = seen = 0
    rows = []
    for line, src in zip(raw, expected, strict=True):
        if not re.fullmatch(r'pro121-coop:(?: -?[0-9]{1,12}){15}', line):
            raise ValueError('bad cooperative row')
        i, due, entered, *fields = map(int, line.split()[1:])
        n, _, _, _, _, _, query, origin, returned, *_ = src
        control = origin == -1
        base = entered if control else query
        if i != n or due != base+offset(origin) or not max(returned, last_end) <= entered:
            raise ValueError('wrong launch or worker clock')
        now = entered
        budget = 32
        looks = []
        again = True
        for j in range(2):
            sample = fields[j*6:j*6+6]
            if not again:
                if any(sample):
                    raise ValueError('unexpected follow-up')
                break
            count, first, start, pos, end, last = sample
            goal = due if j else due-600
            skipped = pos == -2
            if (not 0 <= count <= budget or not max(seen, i+1) <= first <= last <= 96
                    or not now <= start <= end <= base+15000000 or not -2 <= pos < 1646
                    or (vm and pos >= 0) or (count and now >= goal)
                    or (start < goal and count < budget and first == i+1)
                    or (skipped and (start != end or (first == i+1 and start <= base+3500)))
                    or (not skipped and first != i+1)):
                raise ValueError('invalid yield, sample or generation')
            budget -= count
            now, seen = end, last
            stale = last != i+1
            late = end > base+3500
            valid = (not control and pos >= 0 and end-start <= 50 and returned-query <= 50
                     and consistent(origin, pos, start-returned-1, end-query+1))
            fit = valid and eligible(pos) and not stale and not late
            looks.append(dict(yields=count, error_us=start-due, age_us=end-base, line=pos,
                              stale=stale, late=late, valid=valid, fit=fit))
            again = (not stale and end < due and budget and not skipped and
                     (control or (157 <= pos < 1090 and end-start <= 50 and returned-query <= 50)))
        rows.append(dict(index=i, control=control, entry_us=entered-query, yields=32-budget,
                         looks=looks, fit=any(o['fit'] for o in looks)))
        last_end = now
    return dict(motion=baseline, requests=len(rows), controls=sum(r['control'] for r in rows),
                yields=stats([r['yields'] for r in rows]), fits=sum(r['fit'] for r in rows),
                followups=sum(len(r['looks']) == 2 for r in rows),
                recovered=sum(r['fit'] and len(r['looks']) == 2 for r in rows),
                stale=sum(r['looks'][-1]['stale'] for r in rows),
                late=sum(r['looks'][-1]['late'] for r in rows),
                first_error_us=stats([r['looks'][0]['error_us'] for r in rows]),
                callbacks=rows, live_allowed=False, visibility_verified=False)


if __name__ == '__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()), indent=2))
