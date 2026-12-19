"""Check the Pro automatic desktop copy and wait records in an archived session."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_cycle import verify_exit
from pro121_exclusion import audit, receipt
from pro121_scanline import batch, workloads

FIELDS = 'n kind bytes start copy fence clock wait blocked ready max dispatch late copy_ready copy_dispatch'.split()
ROW = re.compile('pro121-copy: ' + ' '.join(k + r'=([0-9]{1,16})' for k in FIELDS))


def measure(text):
    verify_exit(text)
    start = text.index('pro121-cycle: Help rendered')
    end = text.index('pro121-cycle: requesting normal exit')
    lines = [line for line in text[start:end].splitlines() if line.startswith('pro121-copy:')]
    if len(lines) != 24 or text.count('pro121-copy:') != 24:
        raise ValueError('missing, failed or misplaced measurement')
    cases = workloads()
    sizes = [batch(rects).payload for rects in cases.values()]
    rows = []
    earliest = 1
    for i, line in enumerate(lines):
        match = ROW.fullmatch(line)
        if not match:
            raise ValueError('malformed timing record')
        r = dict(zip(FIELDS, map(int, match.groups())))
        if (r['n'] != i or r['kind'] != i % 4 or r['bytes'] != sizes[i % 4] or
                r['start'] < earliest or r['max'] > r['ready'] or
                r['ready'] + r['blocked'] > r['wait'] or
                (r['ready'] and not r['dispatch']) or
                (r['copy_ready'] and not r['copy_dispatch'])):
            raise ValueError(f'inconsistent sample {i}')
        r['ordered'] = r['copy'] + r['fence']
        earliest = r['start'] + r['ordered'] + r['clock'] + 350000
        rows.append(r)

    def stats(group, key):
        data = [row[key] for row in group]
        return dict(min=min(data), median=median(data), max=max(data))

    cases_us = {}
    for i, name in enumerate(cases):
        group = rows[i::4]
        cases_us[name] = {key: stats(group, key) for key in ('copy', 'fence', 'ordered', 'clock', 'copy_ready')}
        us = cases_us[name]['copy']['median']
        cases_us[name]['median_payload_MB_s'] = round(sizes[i]/us, 2) if us else None
    dispatched = [r for r in rows if r['dispatch']]
    return dict(cases=cases_us, samples=rows, wait_samples_with_dispatch=len(dispatched),
                wait_us={k: stats(rows, k) for k in ('wait', 'blocked', 'ready')},
                longest_ready_us=max((r['max'] for r in dispatched), default=None),
                visible_completion_measured=False, hard_bound_established=False,
                native_retirement_allowed=False, native_vtd_allowed=False)


def native(folder, release):
    evidence = audit(folder, release, require_peers=True)
    if not evidence['software_sealed'] or evidence['native_retirement_allowed']:
        raise ValueError('unexpected submission policy')
    return dict(session=folder.name, release=release, **measure(receipt(folder, release)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(native(args.session, args.release), indent=2))
