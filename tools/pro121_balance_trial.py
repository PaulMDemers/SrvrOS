"""Stage or replay alternating flush sweeps over unbound Pro memory."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_efi_report import FILES
from pro121_publish_trial import publication
from pro121_select_trial import CASES, coverage

VERSION = boot.PRO121_BALANCE_VERSION
PAIRS = 20
STEPS = (PAIRS+1)*2*len(CASES)
HEADER = f'pro121-balance: complete=1 steps={STEPS} warmup=1 pairs={PAIRS} device_reads=0 grants=0'


def distribution(values):
    ordered = sorted(values)
    return dict(min=min(ordered), median=median(ordered), p95=ordered[(95*len(ordered)-1)//100],
                max=max(ordered))


def compare(samples, *, paths=False, hybrid=False):
    """20 matched pairs for one case. Positive differences favor the candidate."""
    measured = [r for r in samples if r['pair']]
    tiles = sorted((r for r in measured if r['policy'] == 'tiles'), key=lambda r: r['pair'])
    candidate = 'hybrid' if hybrid else 'lines'
    lines = sorted((r for r in measured if r['policy'] == candidate), key=lambda r: r['pair'])
    require([r['pair'] for r in tiles] == [r['pair'] for r in lines] == list(range(1, PAIRS+1)),
            'missing policy or pair')
    phases = {}
    transfer = ('copy_flush_us',) if paths else ('fill_us', 'flush_us')
    for phase in ('mark_us', *transfer, 'update_us', 'verify_us'):
        a, b = ([r[phase] for r in group] for group in (tiles, lines))
        delta = [t-l for t, l in zip(a, b)]
        # Pair 1 starts with the candidate. Retain all negative differences.
        key = 'hybrid' if hybrid else 'line'
        phases[phase] = {
            'tiles': distribution(a), candidate: distribution(b),
            f'tile_minus_{key}': distribution(delta),
            f'{candidate}_first_median': median(delta[::2]), 'tiles_first_median': median(delta[1::2]),
            f'{key}_wins': sum(d > 0 for d in delta), 'ties': delta.count(0), 'paired_deltas': delta,
        }
    return phases


def alternating_records(text, prefix, steps):
    lines = text.splitlines()
    header = HEADER.replace('pro121-balance:', prefix).replace(f'steps={STEPS}', f'steps={steps}')
    rows = [s for s in lines if s.startswith(('pro121-balance:', 'pro121-paths:', 'pro121-hybrid:'))]
    require(len(rows) == steps+1 and rows[0] == header, 'incomplete alternating receipt')
    start = lines.index(header)
    end = start+len(rows)
    require(start and lines[start-1].startswith('pro121-private: phase=6 reason=0 ') and
            lines[start:end] == rows and end < len(lines) and lines[end].startswith('pro121-publish: complete=1 '),
            'misplaced alternating receipt')
    full = publication('\n'.join(lines[:start]+lines[end:]))
    require(full['primary_flags_and'] == full['primary_flags_or'] == 1, 'unexpected primary flags')
    previous = re.findall(r'^pro121-publish: band=5 pass=1 .* end=(\d+)$', text, re.M)
    boundary = re.findall(r'^pro121-cache: checkpoint=1 .* begin=(\d+) end=', text, re.M)
    require(len(previous) == len(boundary) == 1, 'missing timing boundaries')
    return full, rows[1:], int(previous[0]), int(boundary[0])


def balanced(text, *, paths=False):
    prefix = 'pro121-paths:' if paths else 'pro121-balance:'
    full, rows, last, limit = alternating_records(text, prefix, STEPS)
    counts = coverage(include_rows=True)
    measurements = []
    for i, row in enumerate(rows):
        sweep, k = divmod(i, len(CASES))
        pair, second = divmod(sweep, 2)
        precise = (0, 1, 1, 0)[sweep % 4]
        count, tiles, checks = counts[k]
        flushed = count if precise else tiles*64
        copied = flushed if paths else count
        fields = f'{copied},{tiles},{flushed},' + (f'{checks},' if paths else '')
        timestamps = r'(\d+),(\d+),(\d+),(\d+)' if paths else r'(\d+),(\d+),(\d+),(\d+),(\d+)'
        match = re.fullmatch(f'{prefix} {i},{k%2},{precise},{fields}'+timestamps, row)
        require(match, f'wrong order, policy, slot or dirty coverage at step {i}')
        times = list(map(int, match.groups()))
        begin, marked, *middle, fenced, finish = times
        require(last <= begin and times == sorted(times) and fenced < finish <= min(limit, begin+250000),
                f'invalid timing at step {i}')
        if paths:
            transfer = dict(row_checks=checks, copied_lines=copied, copy_flush_us=fenced-marked)
        else:
            transfer = dict(fill_us=middle[0]-marked, flush_us=fenced-middle[0])
        measurements.append(dict(pair=pair, second=bool(second), case=CASES[k], slot=k%2,
                                 policy='lines' if precise else 'tiles', dirty_lines=count,
                                 tiles=tiles, flushed=flushed, mark_us=marked-begin,
                                 update_us=fenced-begin, verify_us=finish-fenced, **transfer))
        last = finish
    summary = {case: compare(measurements[k::len(CASES)], paths=paths) for k, case in enumerate(CASES)}
    return dict(baseline=full, measurements=measurements, summary=summary, warmup_pairs=1,
                measured_pairs=PAIRS, cpu_readback=True, device_readbacks=0,
                gpu_visibility_verified=False, grants=0, flip_allowed=False)


def replay_logs(session, logs, release):
    cache = cache_replay(session, logs, release, publish=True, balanced=True)
    return dict(balanced(logs['exit.log'].decode()), cache=cache)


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
