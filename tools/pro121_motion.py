"""Read the Pro's interactive scanline receipt. No panel visibility inference."""
import re
from pro121_cycle import verify_exit


def analyze(text, *, vm=False, sweep=False):
    verify_exit(text, motion=True)
    phases = re.findall(r'pro121-motion-phase: (\d+) elapsed=(\d+)', text)
    if [int(p) for p, _ in phases] != [1, 2, 3, 4, 5]:
        raise ValueError('Missing motion prompt')
    schedule = (4,8,24,29,45) if sweep else (4,14,24,34,44)
    for i, (_, t) in enumerate(phases):
        if not 0 <= int(t) - schedule[i] * 1_000_000 < 1_000_000:
            raise ValueError('Delayed motion prompt')
    if text.count('pro121-motion-end: phase=5 pending=0 bad=0') != 1:
        raise ValueError('Incomplete motion run')
    if not vm and text.count('pro121-scan-check: active=1 valid=1 clean=1') != 1:
        raise ValueError('Unqualified scanline observer')
    keys = 'phase kind batches retries recovered missed merged invalid late gap_sum gap_max complete_sum complete_max'.split()
    lines = re.findall(r'pro121-motion: ' + ' '.join(k + r'=(\d+)' for k in keys) + r'(?=\s|$)', text)
    if len(lines) != 12:
        raise ValueError('Missing or duplicate counters')
    rows = []
    for i, line in enumerate(lines):
        r = dict(zip(keys, map(int, line)))
        n = r['retries']
        if ((r['phase'], r['kind']) != (1+i//3, i%3) or
                n != r['recovered'] + r['missed'] or not r['merged'] <= n <= r['batches'] or
                (r['phase'] % 2 and (n or r['invalid'] or r['late'])) or
                r['invalid'] + r['late'] > r['batches'] or
                r['gap_max'] > r['complete_max'] or r['gap_sum'] > r['complete_sum']):
            raise ValueError('Inconsistent motion counters')
        for k in ('gap', 'complete'):
            total, maximum = r[k+'_sum'], r[k+'_max']
            if not maximum <= total <= n*maximum or (n and not maximum):
                raise ValueError('Inconsistent elapsed times')
            r[k+'_mean_us'] = total / n if n else None
        rows.append(r)
    counts = [rows[i]['batches'] for i in (1,4,8,11)]
    if sweep:
        counts = [rows[i]['batches'] for i in (5,11)]
    scan = [r for r in rows if not r['phase'] % 2]
    summary = re.findall(r'pro121-scan: probes=0 fits=(\d+) deferred=(\d+) fallback=(\d+) invalid=(\d+) late=(\d+) pending=0 recovered=(\d+) missed=(\d+)',text)
    if len(summary) != 1:
        raise ValueError('Missing scan summary')
    fits, deferred, fallback, invalid, late, recovered, missed = map(int, summary[0])
    if [fits+fallback,deferred,invalid,late,recovered,missed] != [
            sum(r[k] for r in scan) for k in ('batches','retries','invalid','late','recovered','missed')]:
        raise ValueError('Scan totals disagree')
    if vm and (min(counts)<3 or fits or deferred or invalid!=fallback):
        raise ValueError(f'VM input or fallback incomplete {counts}')
    return dict(counts=counts,rows=rows,fits=fits,fallback=fallback,invalid=invalid,
                recovered=recovered,missed=missed,late=late)
