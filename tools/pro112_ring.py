"""Compare matched xHCI events in alternating 120-frame Pro11,2 blocks."""
import argparse
from bisect import bisect_right
from collections import defaultdict
import json
from pathlib import Path
import re

from pro112_pointer import analyze, stats, xy


def compare(text):
    base = analyze(text)
    if base['sum_mismatches']:
        raise ValueError('motion conservation failed')
    lines = re.findall(r'^pro112-ring: v=1 (.+)$', text, re.M)
    counters = [dict((k, int(v)) for k, v in re.findall(r'(\w+)=(\d+)', line)) for line in lines]
    if len(counters) != 2 or [v['mode'] for v in counters] != [0, 1] or counters[0]['served']:
        raise ValueError('invalid observation/service receipts')
    hub_lines = re.findall(r'^pro112-hubpair: v=1 (.+)$', text, re.M)
    if hub_lines:
        if len(hub_lines) != 2:
            raise ValueError('incomplete hub counters')
        for mode, line in enumerate(hub_lines):
            hub = {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)}
            if (hub['mode'] != mode or not 0 <= hub['pairs'] <= hub['quiet'] <= hub['hub']
                    <= hub['ep0'] <= hub['transfers'] <= counters[mode]['other']
                    or hub['pairs'] > counters[mode]['served']):
                raise ValueError('inconsistent hub counters')
            counters[mode].update(hub)
    rows = [list(map(int, line.split()[1:])) for line in text.splitlines() if line.startswith('p112 ')]
    frames = [(b, t, c, flags) for k, t, a, b, c, flags in rows if k == 3]
    arms = [f[0] for f in frames]
    modes = [defaultdict(list), defaultdict(list)]
    for arm, t, n, mode in frames:
        if mode != (n//120)%2:
            raise ValueError('unexpected comparison phase')
        modes[mode]['arm_to_accept_us'].append(t-arm)
    # Attribute residence to the block where the event was seen. A motion
    # consumed after that flip can first appear on a later frame.
    motion = []
    pending = []
    inline = 0
    for k, t, a, b, c, flags in rows:
        if k == 1:
            if flags & (1 << 21):
                inline += 1
                if not a:
                    raise ValueError('unobserved service')
            if a:
                i = bisect_right(arms, a)-1
                if i < 0 or a > frames[i][1]:
                    # A clipped prefix can start or end partway through a flip.
                    if not base['full'] or i != len(frames)-1:
                        raise ValueError('observation outside latch wait')
                    continue
                mode = frames[i][3]
                if flags & (1 << 21) and (not mode or t > frames[i][1]):
                    raise ValueError('service outside active wait')
                modes[mode]['seen_to_dispatch_us'].append(t-a)
                modes[mode]['depth'].append((flags >> 22) & 7)
            if c and flags & (1 << 16):
                motion.append((a, mode if a else None))
        elif k == 2:
            pending.append((a, motion, max(map(abs, xy(c))), bool(flags)))
            motion = []
        elif k == 3:
            # Omit the transition frame from unpaired queue comparisons.
            for oldest, parts, step, held in pending:
                if c % 120 and oldest >= arms[0]:
                    group = modes[flags]
                    group['held_us' if held else 'unheld_us'].append(t-oldest)
                    group['step_px'].append(step)
                    group['motion_reports_per_scan'].append(len(parts))
                for seen, mode in parts:
                    if seen:
                        modes[mode]['seen_to_accept_us'].append(t-seen)
            pending.clear()
    if inline > counters[1]['served']:
        raise ValueError('dispatch exceeds service count')
    return dict(full=base['full'], frames=len(frames), inline_reports=inline,
                phases=[dict(ring=counters[i], metrics={k: stats(v) for k, v in modes[i].items()})
                        for i in range(2)])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    print(json.dumps(compare(parser.parse_args().log.read_text(errors='replace')), indent=2))
