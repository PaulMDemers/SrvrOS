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
HANDOFF_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 handoff=1 policy=observe'
SELECT_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 handoff=1 lead_us=80 policy=selective-wait'

STOP_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 handoff=1 lead_us=80 stop_every=6 policy=stop-wait'

COALESCE_END = 'pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 handoff=1 lead_us=80 stop_every=6 policy=coalesce'


def stagger_delay(i):
    return 0 if i < 16 else (0,1600,800,2400,400,2000,1200,2800)[i%8]


def selective_delay(i, line, width, age, *, stop=False):
    room = 10000 if stop else min(1600,3200-stagger_delay(i))
    if not 157 <= line < 1090 or not 0 <= width <= min(age,50):
        return 0
    target = offset(line)
    return min(room,target+80)-age if age < target <= room else 0


def check_delay(delay, begin, issued, end, n, cap=768):
    if not delay:
        if n or issued or begin != end:
            raise ValueError('altered control move')
    elif (not 1 <= n <= cap or not begin <= issued <= end or issued >= begin+delay
          or (n == 1 and issued != begin) or (n < cap and end < begin+delay)):
        raise ValueError('invalid stagger yield')


def check_stagger(text, body, marker, launches):
    count = text.count('pro121-stagger:')
    if marker not in (STAGGER_END, HANDOFF_END, SELECT_END, STOP_END, COALESCE_END):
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
        check_delay(delay, begin, issued, end, n)
        if not delay:
            continue
        capped += n == 768
        errors.append(end-begin-delay)
    return dict(shifted=len(errors), capped=capped, error_us=stats(errors))


def handoff_records(text, body, marker, launches, vm):
    count = text.count('pro121-handoff:')
    if marker not in (HANDOFF_END, SELECT_END, STOP_END, COALESCE_END):
        if count:
            raise ValueError('unexpected handoff evidence')
        return launches, []
    records = [s for s in body.split(marker)[0].splitlines() if s.startswith('pro121-handoff:')]
    if count != 96 or len(records) != count:
        raise ValueError('incomplete handoff evidence')
    requests, observed = [], []
    for src, record in zip(launches, records, strict=True):
        if not re.fullmatch(r'pro121-handoff:(?: -?[0-9]{1,12}){9}', record):
            raise ValueError('malformed handoff')
        i, a, line, b, begin, issued, end, n, seen = map(int,record.split()[1:])
        if (i != src[0] or not src[5] <= a <= b <= begin <= end <= src[6]
                or not -1 <= line < 1646 or (vm and line != -1) or not 0 <= seen <= i+1):
            raise ValueError('handoff outside move')
        stop = marker in (STOP_END, COALESCE_END) and i%6 == 5
        if marker in (SELECT_END, STOP_END, COALESCE_END):
            delay = selective_delay(i,line,b-a,begin-a,stop=stop)
        else:
            delay = min(1600,3200-stagger_delay(i)) if i >= 16 else 0
        check_delay(delay, begin, issued, end, n, 3072 if stop else 768)
        requests.append(src[:6]+[a,line,b]+src[9:])
        observed.append((seen,end-begin-delay,delay))
    return requests, observed


def score_handoff(requests, launches, observed, rows, *, stops=False, merge=None):
    if not observed:
        return None
    by_id = {r['index']+1:r for r in rows}
    previous = received = matched = qualified = 0
    latencies, errors = [], []
    initial = gained = lost = invalid = 0
    delays, releases = [], []
    for req, src, (seen,error,delay) in zip(requests, launches, observed, strict=True):
        i, _, _, pre, before, pre_end, a, line, b, *_ = req
        c, fresh, d, _, fence, post_begin, after, post_end = src[6:]
        if delay:
            delays.append(delay)
            errors.append(error)
        bad = (min(before,line,fresh,after) < 0 or max(pre_end-pre,b-a,d-c,post_end-post_begin)>50
                or not consistent(before,line,a-pre_end-1,b-pre+1)
                or not consistent(line,fresh,c-b-1,d-a+1)
                or not consistent(fresh,after,post_begin-d-1,post_end-c+1))
        if bad:
            invalid += 1
        else:
            initial += eligible(line)
            gained += not eligible(line) and eligible(fresh)
            lost += eligible(line) and not eligible(fresh)
        repaired = merge is not None and i in merge['repairs']
        fallback = merge is not None and i in merge['fallback']
        if stops and i%6 == 5:
            duration = fence-a+1
            if repaired:
                outcome = 'repair'
            elif bad:
                outcome = 'invalid'
            elif duration > 20000 or fence-c+1 > 1545:
                outcome = 'overrun'
            elif not eligible(fresh):
                outcome = 'outside'
            elif fallback:
                outcome = 'fallback'
            else:
                outcome = 'fit'
            releases.append(dict(index=i, x=src[2], requested_us=delay,
                                 order_us=duration, line=fresh, outcome=outcome))
        if seen < previous or (seen and seen not in by_id):
            raise ValueError('unpublished worker generation')
        previous = seen
        if not seen:
            continue
        row = by_id[seen]
        look = row['looks'][-1]
        origin = requests[seen-1][6]
        completed = origin+look['age_us']+(row['entry_us'] if row['control'] else 0)
        if completed > c:
            raise ValueError('worker not finished at acquisition')
        if seen != i+1:
            continue
        received += 1
        if look['stale']:
            raise ValueError('future scene before same-generation copy')
        if not look['fit']:
            continue
        matched += 1
        latencies.append(c-completed)
        # Every check below scores recorded evidence only. A worker hit
        # alone is insufficient even when the compositor saw its reply.
        if (min(before,line,fresh,after) >= 0 and eligible(fresh)
                and max(pre_end-pre,b-a,d-c,post_end-post_begin) <= 50
                and not repaired and not fallback and d-a <= 3500 and 0 < fence-c+1 <= 1545
                and consistent(before,line,a-pre_end-1,b-pre+1)
                and consistent(line,fresh,c-b-1,d-a+1)
                and consistent(look['line'],fresh,c-completed-1,d-origin-row['entry_us']-look['elapsed_us']+1)
                and consistent(fresh,after,post_begin-d-1,post_end-c+1)):
            qualified += 1
    summary = None
    if stops:
        summary = dict(count=len(releases), delayed=sum(bool(r['requested_us']) for r in releases),
                       fits=sum(r['outcome']=='fit' for r in releases),
                       order_us=stats([r['order_us'] for r in releases]), rows=releases)
    return dict(stops=summary, received=received, worker_hits=matched, confirmed=qualified,
                initial=initial, gained=gained, lost=lost, invalid=invalid,
                delayed=len(delays), requested_us=sum(delays),
                sample_to_query_us=stats(latencies), gap_error_us=stats(errors))


def measure(text, vm=False):
    baseline = motion(text, vm=vm)
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    marker = next((m for m in (COALESCE_END, STOP_END, SELECT_END, HANDOFF_END, STAGGER_END, TIMED_END) if m in body.splitlines()), END)
    timed = marker != END
    cap = 384 if timed else 32
    raw = [s for s in body.split(marker)[0].splitlines() if s.startswith('pro121-coop:')]
    launches = [list(map(int, s.split()[1:])) for s in text.splitlines() if s.startswith('pro121-glide:')]
    stagger = check_stagger(text, body, marker, launches)
    requests, observed = handoff_records(text, body, marker, launches, vm)
    from pro121_coalesce import check_merge
    if (marker == COALESCE_END) != baseline['coalescing']:
        raise ValueError('mismatched delivery mode')
    merge = check_merge(text, body, marker, requests, launches, baseline['coalescing'])
    if merge is not None:
        baseline['pending'] = False  # The final stop must have a complete upload.
        baseline['superseded'] = len(merge['held'])-len(merge['interrupted'])
    passes = None
    if any(tag in text for tag in ('pro121-pass','pro121-write:','pro121-stop:')):
        from pro121_pass import inspect
        passes = inspect(text,launches,merge,vm)
    expected = [r for r in requests if 0 < offset(r[7]) <= 3500]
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
    handoff = score_handoff(requests, launches, observed, rows,
                            stops=marker in (STOP_END, COALESCE_END), merge=merge)
    result = dict(motion=baseline, stagger=stagger, handoff=handoff, merge=merge,
                selective=marker in (SELECT_END, STOP_END, COALESCE_END), waited=len(waited),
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
    if passes is not None:
        result['passes'] = passes
    return result


if __name__ == '__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()), indent=2))
