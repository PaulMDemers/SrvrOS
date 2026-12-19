"""Check Pro automatic desktop timer-worker dispatch, independently of presentation."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_cycle import verify_exit
from pro121_dsl import verify
from pro121_exclusion import receipt
from pro121_upload import parse_pairs

FIELDS = 'n arm fire start end blocked ready maximum dispatch timeouts late_ticks wake run reason'.split()
ROW = re.compile(r'pro121-timer:(?: [0-9]{1,16}){14}')
END = re.compile(r'pro121-timer-end: samples=48 loads=(\d+) joined=1 schedule=0')


def stats(values):
    return dict(min=min(values), median=median(values), max=max(values))


def measure(text):
    verify_exit(text)
    lo = text.index('pro121-cycle: Help rendered')
    hi = text.index('pro121-cycle: requesting normal exit')
    records = [s for s in text[lo:hi].splitlines() if s.startswith('pro121-timer')]
    footer = END.fullmatch(records[-1]) if records else None
    if (not footer or not 1 <= int(footer[1]) <= 56 or len(records) != 49 or
            text.count('pro121-timer') != 49):
        raise ValueError('missing, extra or incomplete worker records')
    rows = []
    for i, line in enumerate(records[:-1]):
        if not ROW.fullmatch(line):
            raise ValueError('invalid timer record')
        r = dict(zip(FIELDS, map(int, line.split()[1:])))
        due = r['arm']+1000
        if (r['n'] != i or not 0 < r['start'] <= r['arm'] < due <= r['fire'] <= r['end'] or
                (rows and rows[-1]['end'] > r['start']) or
                r['blocked']+r['ready'] > r['end']-r['start'] or
                r['maximum'] > r['ready'] or r['timeouts'] > r['dispatch'] or
                (r['ready'] and not r['dispatch']) or
                (r['maximum'] and not (r['start'] <= r['wake'] <= r['run'] <= r['end']
                                       and r['run']-r['wake'] == r['maximum']))):
            raise ValueError(f'inconsistent timer observation {i}')
        r.update(load='idle' if i < 24 else 'active', path='tick' if i % 2 else 'absolute',
                 due=due, late_us=r['fire']-due)
        # The trace stamps only its longest ready interval. Attribute wake
        # and resume to the timer only for an unambiguous single timeout.
        if (r['dispatch'] == r['timeouts'] == 1 and r['reason'] == 2 and
                r['maximum'] and r['arm'] <= r['wake'] <= r['run'] <= r['fire']):
            r.update(wake_offset_us=r['wake']-due, resume_us=r['fire']-r['run'])
        rows.append(r)
    cases = {}
    for load in ('idle', 'active'):
        for path in ('absolute', 'tick'):
            group = [r for r in rows if r['load'] == load and r['path'] == path]
            if not any(r['timeouts'] for r in group):
                raise ValueError('no observed timer wake')
            single = [r for r in group if 'wake_offset_us' in r]
            cases[load+'_'+path] = dict(
                samples=len(group), single_timeout=len(single),
                wake_offset_us=stats([r['wake_offset_us'] for r in single]) if single else None,
                resume_us=stats([r['resume_us'] for r in single]) if single else None,
                within_us={str(n): sum(r['late_us'] <= n for r in group) for n in (50, 74, 500)},
                **{k: stats([r[k] for r in group]) for k in ('late_us', 'blocked', 'ready', 'maximum')})
    return dict(cases=cases, samples=rows, loads=int(footer[1]),
                longest_ready_us=max(r['maximum'] for r in rows),
                wait_samples_with_dispatch=sum(bool(r['dispatch']) for r in rows),
                hardware_timer_changed=False, hard_bound_established=False,
                live_scheduling_allowed=False, native_retirement_allowed=False,
                native_vtd_allowed=False, mapping_allowed=False)


def correlate(report, pairs):
    rows = report['samples']
    load = [p for p in pairs if p['rect'][0] == 0 and p['rect'][2:] == (2560, 104)]
    if (len(load) != report['loads'] or
            any(p['rect'][1] != i % 15 * 104 or p['pre']['begin'] < rows[23]['end']
                for i, p in enumerate(load))):
        raise ValueError('missing or misplaced active load')
    for r in rows:
        r['overlap'] = [p['index'] for p in pairs if
                        p['pre']['begin'] < r['fire'] and p['post']['end'] > r['arm']]
    for key, case in report['cases'].items():
        group = [r for r in rows if r['load']+'_'+r['path'] == key]
        case['with_load'] = sum(any(p['index'] in r['overlap'] for p in load) for r in group)
        case['with_upload'] = sum(bool(r['overlap']) for r in group)
        if key.startswith('active') and not case['with_load']:
            raise ValueError('no overlapping workload for '+key)
    report.update(matched=len(load), other_uploads=len(pairs)-len(load), uploads=pairs,
                  unqualified=[p['index'] for p in pairs if not p['nominal_consistent']])


def native(folder, release):
    if not verify(folder, release)['nominal_consistent']:
        raise ValueError('invalid baseline')
    text = receipt(folder, release)
    report = measure(text)
    correlate(report, parse_pairs(text))
    return dict(session=folder.name, release=release, **report)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    result = native(args.session, args.release)
    print(json.dumps(result, indent=2))
    if result['unqualified']:
        raise SystemExit('review scanline exceptions')
