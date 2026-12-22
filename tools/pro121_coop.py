"""Check the Pro observation worker against the original launch and image."""
import json
from pathlib import Path
import re
import sys

from pro121_burst_trace import consistent, stats
from pro121_dispatch import offset
from pro121_glide import eligible, measure as motion

END = 'pro121-coop-end: joined=1 policy=observe'
TIMED_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 policy=observe'

STAGGER_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 policy=observe'


def stagger_delay(i):
    return 0 if i < 16 else (0,1600,800,2400,400,2000,1200,2800)[i%8]


def check_stagger(text, body, marker, launches):
    count = text.count('pro121-stagger:')
    if marker != STAGGER_END:
        if count:
            raise ValueError('unexpected stagger records')
        return None
    records = [s for s in body.split(marker)[0].splitlines() if s.startswith('pro121-stagger:')]
    if count != 96 or len(records) != count:
        raise ValueError('incomplete stagger evidence')
    last = capped = 0
    errors = []
    for src, record in zip(launches, records, strict=True):
        if not re.fullmatch(r'pro121-stagger:(?: [0-9]{1,12}){5}', record):
            raise ValueError('malformed stagger record')
        i, begin, issued, end, n = map(int, record.split()[1:])
        if i != src[0] or not 0 < begin <= end <= src[3] or begin < last:
            raise ValueError('stagger outside move boundary')
        last = src[-1]
        delay = stagger_delay(i)
        if not delay:
            if n or issued or begin != end:
                raise ValueError('altered control move')
            continue
        if (not 1 <= n <= 768 or not begin <= issued <= end or issued >= begin+delay
                or (n == 1 and issued != begin) or (n < 768 and end < begin+delay)):
            raise ValueError('invalid stagger yield')
        capped += n == 768
        errors.append(end-begin-delay)
    return dict(shifted=len(errors), capped=capped, error_us=stats(errors))


def measure(text, vm=False):
    baseline = motion(text, vm=vm)
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    marker = next((m for m in (STAGGER_END, TIMED_END) if m in body.splitlines()), END)
    timed = marker != END
    cap = 384 if timed else 32
    raw = [s for s in body.split(marker)[0].splitlines() if s.startswith('pro121-coop:')]
    launches = [list(map(int, s.split()[1:])) for s in text.splitlines() if s.startswith('pro121-glide:')]
    stagger = check_stagger(text, body, marker, launches)
    expected = [r for r in launches if 0 < offset(r[7]) <= 3500]
    if (not expected or len(raw) != len(expected) or text.count('pro121-coop:') != len(raw)
            or text.count('pro121-coop-end:') != 1 or marker not in body.splitlines() or 'pro121-dispatch:' in text):
        raise ValueError('incomplete cooperative worker evidence')
    last_end = seen = 0
    rows = []
    for line, src in zip(raw, expected, strict=True):
        columns = 17 if timed else 15
        if not re.fullmatch(r'pro121-coop:(?: -?[0-9]{1,12}){' + str(columns) + '}', line):
            raise ValueError('bad cooperative row')
        i, due, entered, *fields = map(int, line.split()[1:])
        n, _, _, _, _, _, query, origin, returned, *_ = src
        control = origin == -1
        base = entered if control else query
        if i != n or due != base+offset(origin) or not max(returned, last_end) <= entered:
            raise ValueError('wrong launch or worker clock')
        now = entered
        budget = cap
        wait_end = entered+1500 if timed else due
        looks = []
        again = True
        for j in range(2):
            sample = fields[j*6:j*6+6]
            last_start = fields[12+j] if timed else 0
            if not again:
                if any(sample) or last_start:
                    raise ValueError('unexpected follow-up')
                break
            count, first, start, pos, end, last = sample
            goal = min(wait_end, due if j else due-600)
            if timed and (not now <= last_start < goal or last_start > start) and count:
                raise ValueError('yield issued beyond budget')
            if last_start and not count:
                raise ValueError('unexpected yield timestamp')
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
            looks.append(dict(yields=count, elapsed_us=start-entered, error_us=start-due, age_us=end-base, line=pos,
                              stale=stale, late=late, valid=valid, fit=fit))
            again = (not stale and end < min(due, wait_end) and budget and not skipped and
                     (control or (157 <= pos < 1090 and end-start <= 50 and returned-query <= 50)))
        rows.append(dict(index=i, control=control, entry_us=entered-query, yields=cap-budget,
                         looks=looks, fit=any(o['fit'] for o in looks)))
        last_end = now
    waited = [r for r in rows if r['yields'] and not r['control']]
    return dict(motion=baseline, stagger=stagger, waited=len(waited),
                waited_fits=sum(r['fit'] for r in waited),
                beyond_32=sum(r['yields']>32 for r in waited),
                beyond_32_fits=sum(r['fit'] and r['yields']>32 for r in waited),
                yield_cap=cap, wait_limit_us=1500 if timed else None,
                exhausted=sum(r['yields']==cap for r in rows),
                elapsed_us=stats([r['looks'][-1]['elapsed_us'] for r in rows]),
                final_error_us=stats([r['looks'][-1]['error_us'] for r in rows]), requests=len(rows), controls=sum(r['control'] for r in rows),
                yields=stats([r['yields'] for r in rows]), fits=sum(r['fit'] for r in rows),
                followups=sum(len(r['looks']) == 2 for r in rows),
                recovered=sum(r['fit'] and len(r['looks']) == 2 for r in rows),
                stale=sum(r['looks'][-1]['stale'] for r in rows),
                late=sum(r['looks'][-1]['late'] for r in rows),
                first_error_us=stats([r['looks'][0]['error_us'] for r in rows]),
                callbacks=rows, live_allowed=False, visibility_verified=False)


if __name__ == '__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()), indent=2))
