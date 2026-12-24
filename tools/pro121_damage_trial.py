"""Stage or replay ordered desktop damage on the two unbound Pro surfaces."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_damage import RECORDED, STEPS, coverage, fixture
from pro121_efi_report import FILES
from pro121_publish_trial import publication

VERSION = boot.PRO121_DAMAGE_VERSION
EARLY = b'pro121-damage-log: early capacity=131072'
HEADER = 'pro121-damage: complete=1 steps=1272 recorded=625 stress=4 device_reads=0 grants=0'


def summary(pairs):
    require(pairs, 'empty group')
    hybrid, tiles = zip(*pairs)
    def total(data, field):
        return sum(row[field] for row in data)
    deltas = [t['update_us']-h['update_us'] for h, t in pairs]
    return dict(count=len(pairs), hybrid_us=total(hybrid, 'update_us'), tiles_us=total(tiles, 'update_us'),
                saved_us=sum(deltas), median_saved_us=median(deltas),
                tracking_extra_us=total(hybrid, 'mark_us')-total(tiles, 'mark_us'),
                hybrid_wins=sum(d > 0 for d in deltas), ties=deltas.count(0),
                copied_bytes_saved=64*(total(tiles, 'lines')-total(hybrid, 'lines')))


def damage(text):
    groups = fixture()
    order = [(n, sweep == 0) for sweep in range(2) for n in range(STEPS)]
    return decode(text, HEADER, groups, order)


def decode(text, header, groups, order):
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith(('pro121-damage:', 'pro121-shapes:', 'p121d:'))]
    require(len(rows) == 1+len(order) and rows[0] == header, 'incomplete damage replay')
    first = lines.index(header)
    end = first+len(rows)
    require(first and lines[first-1].startswith('pro121-private: phase=6 reason=0 ') and
            lines[first:end] == rows and end < len(lines) and lines[end].startswith('pro121-publish: complete='),
            'misplaced damage replay')
    baseline = publication('\n'.join(lines[:first]+lines[end:]))
    require(baseline['primary_flags_and'] == baseline['primary_flags_or'] == 1, 'unexpected primary flags')
    prior = re.findall(r'^pro121-publish: band=5 pass=1 .* end=(\d+)$', text, re.M)
    boundary = re.findall(r'^pro121-cache: checkpoint=1 .* begin=(\d+) end=', text, re.M)
    require(len(prior) == len(boundary) == 1, 'missing timing boundaries')
    last, limit = int(prior[0]), int(boundary[0])
    counts = list(coverage(groups))
    samples = []
    for i, row in enumerate(rows[1:]):
        n, hybrid = order[i]
        selective, tiles, checks, full = counts[n]
        route = 1+full if hybrid else 0
        copied = selective if route else tiles*64
        match = re.fullmatch(rf'p121d: {i},{n%2},{route},{copied},{tiles},{checks},'
                             r'(\d{1,16}),(\d{1,6}),(\d{1,6}),(\d{1,6})', row)
        require(match, f'wrong order, slot, route or footprint at step {i}')
        begin, mark, update, elapsed = map(int, match.groups())
        require(last <= begin and mark <= update < elapsed <= 250000 and begin+elapsed <= limit,
                f'invalid damage timing at step {i}')
        samples.append(dict(index=n, slot=n%2, route=('tiles', 'selective', 'full')[route],
                            rectangles=len(groups[n]), lines=copied, tiles=tiles, rows=checks,
                            mark_us=mark, copy_flush_us=update-mark, update_us=update, verify_us=elapsed-update))
        last = begin+elapsed
    a, b = samples[:STEPS], samples[STEPS:2*STEPS]
    pairs = list(zip(a, b) if order[0][1] else zip(b, a))
    recorded = pairs[:RECORDED]
    stats = dict(recorded=summary(recorded), with_drain=summary(pairs[:RECORDED+1]),
                 fragmented=summary([p for p in recorded if p[0]['rectangles'] > 1]),
                 single=summary([p for p in recorded if p[0]['rectangles'] == 1]))
    # Classify by the fraction of the touched tiles' lines actually needed.
    # Pending work belongs to the selected slot. Screen area alone hides this.
    density = {}
    for low, high in ((0, 50), (50, 75), (75, 90), (90, 95), (95, 100), (100, 101)):
        subset = [(h, t) for h, t in recorded if h['route'] == 'selective' and
                  low*t['lines'] <= 100*h['lines'] < high*t['lines']]
        density[str(low)] = summary(subset)
    stats['full_route'] = summary([p for p in recorded if p[0]['route'] == 'full'])
    slots = [summary(pairs[slot:RECORDED+1:2]) for slot in (0, 1)]
    pressure = {label: summary(pairs[i:i+2]) for i, label in
                zip(range(626, 634, 2), ('rows_90', 'stripes_95', 'last_row_clean', 'bands_100'))}
    return dict(baseline=baseline, measurements=samples, summary=stats, synthetic=pressure,
                selective_density_pct=density, slots_with_drain=slots,
                cpu_readback=True, device_readbacks=0, gpu_visibility_verified=False, grants=0, flip_allowed=False)


def verify_early(data, marker=EARLY):
    lines = data.splitlines()
    require(lines.count(marker) == 1 and b'srvros: entering kernel' in lines and
            b'cmdline: ' in data and
            lines.index(b'srvros: entering kernel') < lines.index(marker) and
            data.index(marker) < data.index(b'cmdline: ') and
            b'workspace-log: REFUSED' not in data, 'missing, late or invalid early capture')


def replay_logs(session, logs, release):
    for name in FILES:
        verify_early(logs[name])
    cache = cache_replay(session, logs, release, publish=True, damage=True)
    return dict(damage(logs['exit.log'].decode()), cache=cache)


def replay(folder, release):
    return replay_logs(folder.name, {name: (folder/name).read_bytes() for name in FILES}, release)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--stage', action='store_true')
    group.add_argument('--replay', nargs=2, metavar=('SESSION_DIRECTORY', 'RELEASE'))
    args = parser.parse_args()
    if args.stage:
        print(stage(VERSION))
    else:
        print(json.dumps(replay(Path(args.replay[0]), args.replay[1]), indent=2))
