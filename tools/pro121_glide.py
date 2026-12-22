"""Frozen launch-window replay for automatic Pro Help motion."""
import json
from pathlib import Path
import re
import sys

from pro121_burst_trace import consistent, stats
from pro121_cycle import verify_exit
from pro121_scanline import LINE, CLOCK, VTOTAL

END = 'pro121-glide-end: count=96 strips=8 bytes=3244032 policy=observe'

MERGE_END = 'pro121-glide-end: count=96 max_hold=2 policy=coalesce'


def eligible(line):
    return 1090 <= line < VTOTAL or 0 <= line <= 156


def measure(text, vm=False):
    verify_exit(text)
    body = text.split('pro121-cycle: Help rendered')[1].split('pro121-cycle: requesting normal exit')[0]
    rows = [line for line in body.splitlines() if line.startswith('pro121-glide:')]
    live = MERGE_END in body.splitlines()
    marker = MERGE_END if live else END
    if (len(rows) != 96 or text.count('pro121-glide:') != 96 or
            text.count('pro121-glide-end:') != 1 or marker not in body.splitlines() or
            'pro121-glide:' in body.split(marker)[1]):
        raise ValueError('incomplete motion receipt')
    groups = []
    launches, margins = [], []
    selected_x = 128
    last, x, pending, superseded = 0, 128, False, 0
    for i, record in enumerate(rows):
        if not re.fullmatch(r'pro121-glide:(?: -?[0-9]{1,12}){14}', record):
            raise ValueError('malformed motion sample')
        n, old, new, a, pre, b, c, line, d, returned, fence, e, post, f = map(int,record.split()[1:])
        step = (2,8,16)[i//32]
        phase = ((i+1)*step) % 32
        held = live and returned == fence == 0
        if (n != i or old != x or new != 128+min(phase,32-phase) or
                not last <= a <= b <= c <= d <= e <= f or
                (not held and not d < returned <= fence <= e) or
                (held and (vm or not 157 <= line < 1090 or i%6 == 5)) or
                a <= 0 or f-a > 15000000 or any(not -1 <= v < VTOTAL or
                (vm and v != -1) for v in (pre,line,post))):
            raise ValueError('wrong trajectory, clock or probe')
        x, last = new, f
        if not i%32:
            g = dict(step_pixels=step*2, compose_us=[], ordered_us=[], query_to_order_us=[],
                     rejected=0, before_hits=0, lost_during_compose=0, gained=0,
                     launch_hits=0, late=0, over_budget=0, repeated_x=0)
            groups.append(g)
        g['compose_us'].append(c-b)
        if not held:
            g['ordered_us'].append(fence-d)
            g['query_to_order_us'].append(fence-c+1)
            g['over_budget'] += fence-c+1 > 1545
        if pending:
            superseded += 1
        pending = True
        if (min(pre,line,post)<0 or max(b-a,d-c,f-e)>50 or
                not consistent(pre,line,c-b-1,d-a+1) or not consistent(line,post,e-d-1,f-c+1)):
            g['rejected'] += 1
            continue
        g['before_hits'] += eligible(pre)
        g['lost_during_compose'] += eligible(pre) and not eligible(line)
        g['gained'] += not eligible(pre) and eligible(line)
        if eligible(line):
            pending = False
            g['launch_hits'] += 1
            launches.append(c)
            g['repeated_x'] += new == selected_x
            selected_x = new
            # Crossing line zero does not reset the deadline for this update.
            unwrapped = line-VTOTAL if line >= 1090 else line
            margin = (320-8-unwrapped-1)*LINE - (fence-c+1+20)*1000*CLOCK
            margins.append(round(margin/CLOCK/1000, 2))
            g['late'] += margin <= 0
    for g in groups:
        if not vm and g['rejected']==32:
            raise ValueError('no usable motion samples at this speed')
        for k in ('compose_us','ordered_us','query_to_order_us'):
            g[k] = stats(g[k])
    return dict(coalescing=live, groups=groups, superseded=None if vm else superseded,
                launch_gap_us=stats([b-a for a,b in zip(launches,launches[1:])]),
                modeled_margin_us=stats(margins),
                last_selected_x=None if vm else selected_x, final_x=x,
                pending=None if vm else pending, visibility_verified=False, live_allowed=False)


if __name__=='__main__':
    print(json.dumps(measure(Path(sys.argv[1]).read_text()),indent=2))
