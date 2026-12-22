"""Score observed desktop wakes, without granting a presentation policy."""
from pathlib import Path
import json
import re
import sys
from statistics import median

from pro121_cycle import verify_exit
from pro121_scanline import CLOCK, LINE, VTOTAL

END = 'pro121-burst-end: controls=64 copies=64 strips=8 bytes=3244032 policy=observe'


def stats(values):
    if not values:
        return None
    return dict(min=min(values), median=median(values),
                p95=sorted(values)[(95*len(values)-1)//100], max=max(values))


def score(rows):
    hits = safe = rejected = 0
    phases = []
    offsets = []
    next_open = []
    bounded = 0
    ordered = []
    for row in rows:
        i, a, pre, b, c, line, d, returned, fence, e, post, f, ready, switches = row
        ordered.append(fence-d)
        if min(pre, line, post) < 0 or max(b-a, d-c, f-e) > 50:
            rejected += 1
            continue
        # Compare consecutive brackets allowing one line of quantization
        # and 0.2% nominal period error. Preserve suspect rows in the raw log.
        def consistent(left, right, low, high):
            step = (right-left) % VTOTAL
            return any((n-1)*LINE*998 <= high*1000*CLOCK*1000 and
                       (n+1)*LINE*1002 >= low*1000*CLOCK*1000
                       for n in range(step, high*1000*CLOCK//LINE*2+VTOTAL+1, VTOTAL))
        if not (consistent(pre, line, c-b-1, d-a+1) and
                consistent(line, post, e-d-1, f-c+1)):
            rejected += 1
            continue
        phases.append(line)
        delta = (line-1090+VTOTAL//2) % VTOTAL-VTOTAL//2
        offsets.append(round(delta*LINE/CLOCK/1000, 2))
        # Estimate the first upcoming opening from the pre-wait observation.
        # Preserve whole missed turns in addition to nearest-phase error.
        distance = (1090-pre) % VTOTAL or VTOTAL
        next_open.append(round((c+d-a-b)/2-distance*LINE/CLOCK/1000, 2))
        if 1090 <= line < 1157:
            if (d-c+1)*1000*CLOCK < (1157-line-1)*LINE:
                bounded += 1
            hits += 1
            # Entire launch bracket and copy through ordering plus the
            # modeled visibility lag. No direct observation of scanout.
            if (fence-c+1+20)*1000*CLOCK < (VTOTAL+320-8-line-1)*LINE:
                safe += 1
    replay = None
    if phases and all(r[0] >= 64 for r in rows):
        from pro121_coherent import limits
        # Include the entire launch query and one microsecond of rounding.
        # Retain the longest timing even if its line evidence was rejected.
        budget = max(r[8]-r[4]+1 for r in rows)
        lo, hi = limits(budget*1000)
        replay = dict(budget_us=budget, first=lo % VTOTAL, lines=hi-lo,
                      width_us=round((hi-lo)*LINE/CLOCK/1000, 2),
                      hits=sum(lo <= p < hi or lo <= p-VTOTAL < hi for p in phases),
                      prospective=False)
    return dict(count=len(rows), rejected=rejected, sampled_in_window=hits,
                retrospective=replay,
                query_return_in_window=bounded, next_open_error_us=stats(next_open),
                in_window_before_deadline=safe, offset_from_open_us=stats(offsets),
                ordered_us=stats(ordered), ready_us=stats([r[-2] for r in rows]),
                wait_us=stats([r[4]-r[3] for r in rows]),
                fence_us=stats([r[8]-r[7] for r in rows]))


def measure(text, vm=False):
    verify_exit(text)
    rows = []
    last = 0
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    if (text.count('pro121-burst:') != 128 or text.count('pro121-burst-end:') != 1 or
            END not in body or 'pro121-burst:' in body.split(END)[1]):
        raise ValueError('incomplete or misplaced burst receipt')
    for line in body.splitlines():
        if not line.startswith('pro121-burst:'):
            continue
        if not re.fullmatch(r'pro121-burst:(?: -?[0-9]{1,12}){14}', line):
            raise ValueError('malformed burst')
        row = list(map(int, line.split()[1:]))
        i, a, pre, b, c, launch, d, returned, fence, e, post, f, ready, switches = row
        if (i != len(rows) or not 0 < a <= b <= c <= d <= returned <= fence <= e <= f or
                a < last or f-a > 15000000 or not 0 <= ready <= c-b or switches < 0 or
                (ready and not switches) or (i >= 64 and returned <= d) or
                any(x < -1 or x >= VTOTAL or (vm and x != -1) for x in (pre, launch, post))):
            raise ValueError('invalid burst sequence')
        last = f
        rows.append(row)
    if len(rows) != 128:
        raise ValueError('missing rows')
    result = dict(control=score(rows[:64]), combined=score(rows[64:]),
                  visibility_verified=False, live_allowed=False)
    if not vm and any(result[k]['rejected']==64 for k in ('control','combined')):
        raise ValueError('no qualified native windows')
    return result


if __name__ == '__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()), indent=2))
