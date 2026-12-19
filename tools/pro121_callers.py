"""Resolve I/O yield fingerprints against the release ELF and replay graphics budgets."""
import argparse
import json
from pathlib import Path
import re
import subprocess

import hardware_boot
from pro121_exclusion import receipt
from pro121_timer import native
from pro121_windows import observe

LIMITS = (4000, 2000, 1000, 500, 250, 125, 50)


def fingerprint(pc, base):
    x = (pc-base) & 0xffffffff
    return 1+(((x ^ (x >> 16))*2654435761 & 0xffffffff) >> 12)


def map_sites(lines):
    base = None
    sites = []
    name = None
    helper = None
    tail = None
    indirect = []
    for line in lines:
        if line.endswith('>:'):
            name = line.split('<', 1)[1][:-2]
            if name == 'timed_checkpoint':
                helper = int(line.split()[0], 16)
            if name == 'scheduler_io_yield':
                base = int(line.split()[0], 16)
        elif line.endswith(('<scheduler_io_yield>', '<scheduler_io_checkpoint>', '<timed_checkpoint>')):
            fields = line.split()
            # usb_storage's inactive timing path tail-branches. Its two
            # callers supply the actual return sites. Verify the linked target.
            if (name == 'timed_checkpoint' and fields[-1] == '<scheduler_io_checkpoint>'
                    and fields[-3] in ('je', 'jmp')):
                tail = helper
                continue
            if not name or len(fields) != 9 or fields[1] != 'e8' or fields[6] != 'call':
                raise ValueError('unresolved or tail call into scheduler')
            if fields[-1] == '<timed_checkpoint>':
                indirect.append((int(fields[0][:-1], 16), name, int(fields[-2], 16)))
            else:
                sites.append((int(fields[0][:-1], 16), name, fields[-1][1:-1]))
    if tail is not None:
        if not indirect or any(target != tail for _, _, target in indirect):
            raise ValueError('unresolved USB checkpoint')
        sites.extend((pc, name+' via timed_checkpoint', 'scheduler_io_checkpoint')
                     for pc, name, _ in indirect)
    if base is None or len({s[2] for s in sites}) != 2:
        raise ValueError('missing scheduler entry points')
    result = {}
    for pc, name, route in sites:
        tag = fingerprint(pc+5, base)
        if tag in result:
            raise ValueError('ambiguous caller fingerprint')
        result[tag] = dict(function=name, route=route)
    return result


def image_sites(elf):
    output = subprocess.check_output(['objdump', '-d', str(elf)], text=True)
    return map_sites(output.splitlines())


def rows(text, prefix, count):
    if prefix == 'pro121-yield:' and 'pro121-y:' in text:
        from pro121_service import unpack
        yield from unpack(text)
        return
    for line in text.splitlines():
        if line.startswith(prefix):
            if not re.fullmatch(prefix+rf'(?: [0-9]{{1,20}}){{{count}}}', line):
                raise ValueError('malformed '+prefix)
            yield list(map(int, line.split()[1:]))


def decode(text, sites):
    report = observe(text)
    totals = report['totals']
    headers = [s for s in text.splitlines() if s.startswith('pro121-budget:')]
    h = re.fullmatch(r'pro121-budget: v=1 valid=1 points=(\d+) pieces=(\d+) sites=(\d+)', headers[0]) if len(headers)==1 else None
    if not h:
        raise ValueError('invalid or incomplete simulation')
    points, pieces, count = map(int, h.groups())
    if (not 0 < points <= 8192 or points != totals['checkpoints'] or totals['dropped']
            or pieces != totals['pieces'] or pieces > (4352 if 'pro121-service:' in text else 512) or not 0 < count <= 24):
        raise ValueError('inconsistent coverage')
    calls = {}
    for tag, n in rows(text, 'pro121-site:', 2):
        if tag not in sites or tag in calls or not n:
            raise ValueError('unknown or duplicate caller')
        calls[tag] = dict(**sites[tag], count=n)
    if len(calls) != count or sum(c['count'] for c in calls.values()) != totals['io_yield']:
        raise ValueError('inconsistent caller counts')
    tags = list(rows(text, 'pro121-caller:', 3))
    edges = report['shortest']+report['longest']
    if len(tags) != len(edges):
        raise ValueError('missing edge caller')
    seen = {}
    for edge, row in zip(edges, tags):
        index, caller, resume = row
        if index != edge['index'] or seen.setdefault(index, row) != row:
            raise ValueError('caller order mismatch')
        for event, tag in [('io_yield', caller), ('io_resume', resume)]:
            if bool(tag) != (event in edge['window']['last_before_tick_us']) or (tag and tag not in calls):
                raise ValueError('unmatched event')
            edge[event] = sites[tag] if tag else None
    mhz = report['tick']['tsc']['mhz']
    sims = list(rows(text, 'pro121-sim:', 6))
    if tuple(s[0] for s in sims) != LIMITS:
        raise ValueError('invalid budget sequence')
    report['simulation'] = []
    for limit, cuts, peak, copy, overlaps, delay in sims:
        if (cuts > points or not 0 < peak or copy > peak or overlaps > pieces
                or overlaps != sims[0][4] or delay > peak or (not overlaps and delay)):
            raise ValueError('invalid simulation metrics')
        report['simulation'].append(dict(budget_us=limit, extra_cuts=cuts, peak_us=peak/mhz,
                                         copy_peak_us=copy/mhz, nominal_overlaps=overlaps,
                                         max_remaining_us=delay/mhz))
    report['callers'] = calls
    return report


def scenarios(report):
    # Earlier logs have only aggregate checkpoint counts, not positions.
    # Use synthetic spacing and a fresh budget for each measured piece.
    results = []
    for edge in report['longest']+report['shortest']:
        w = edge['window']
        if not w['covers_nominal']:
            continue
        duration = w['duration_us']
        due = duration+w['end_to_tick_us']-edge['offset_us']
        for step in (10, 25, 50, 100, 250, None):
            checkpoints = [] if not step else list(range(step, int(duration), step))
            if len(checkpoints) > w['checkpoints']:
                continue
            for limit in LIMITS:
                last = 0
                stops = []
                for at in checkpoints:
                    if at-last >= limit:
                        stops.append(at)
                        last = at
                cuts = len(stops)
                stops.append(duration)
                results.append(dict(index=edge['index'], kind=w['graphics'], duration_us=duration,
                                    due_us=due, assumed_spacing_us=step, budget_us=limit, cuts=cuts,
                                    remaining_us=next(t for t in stops if t >= due)-due,
                                    overhead_us_by_cost={str(cost): cuts*cost for cost in (1, 5, 20)}))
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('--scenarios', action='store_true')
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    if not re.fullmatch('[0-9a-f]{16}', args.release):
        parser.error('invalid release')
    worker = native(args.session, args.release)
    text = receipt(args.session, args.release)
    if args.scenarios:
        result = dict(synthetic_spacing=scenarios(observe(text)))
    else:
        stage = hardware_boot.STAGE/args.release
        hardware_boot.verify(stage, args.release)
        result = decode(text, image_sites(stage/'srvros.elf'))
    print(json.dumps(dict(session=args.session.name, release=args.release, **result), indent=2))
    if worker['unqualified']:
        raise SystemExit('review scanline exceptions')
