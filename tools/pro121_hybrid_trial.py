"""Stage or replay the Pro hybrid CPU test with independent slot transitions."""
import argparse
import json
from pathlib import Path
import re

from pro121_balance_trial import CASES, PAIRS, STEPS, alternating_records, compare
from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_efi_report import FILES
from pro121_select_trial import coverage

VERSION = boot.PRO121_HYBRID_VERSION
# Each additional check records the slot's effective work after merging
# the new rectangle with damage that has not yet reached that slot.
TRANSITIONS = (
    ('pending_cursor', 1, 48, 8, 4),
    ('supersede_cursor', 2, 256000, 4000, 200),
    ('corner_during_full', 2, 256000, 4000, 200),
    ('corner_catch_up', 1, 1, 1, 1),
    ('restore_full', 2, 256000, 4000, 200),
    ('restore_catch_up', 2, 256000, 4000, 200),
)


def hybrid(text):
    full, rows, last, limit = alternating_records(text, 'pro121-hybrid:', STEPS+len(TRANSITIONS))
    counts = coverage(include_rows=True)
    measurements, transitions = [], []
    for i, row in enumerate(rows):
        sweep, k = divmod(i, len(CASES))
        if i < STEPS:
            pair, second = divmod(sweep, 2)
            candidate = sweep % 4 in (1, 2)
            name = CASES[k]
            route = (2 if name in ('full', 'full_catch_up') else 1) if candidate else 0
            dirty, tiles, checks = counts[k]
        else:
            name, route, dirty, tiles, checks = TRANSITIONS[i-STEPS]
        copied = dirty if route == 1 else tiles*64
        match = re.fullmatch(rf'pro121-hybrid: {i},{k%2},{route},{copied},{tiles},{copied},{checks},'
                             r'(\d+),(\d+),(\d+),(\d+)', row)
        require(match, f'wrong order, slot, hybrid route or coverage at step {i}')
        begin, marked, fenced, finish = map(int, match.groups())
        require(last <= begin <= marked <= fenced < finish <= min(limit, begin+250000),
                f'invalid hybrid timing at step {i}')
        observation = dict(case=name, slot=k%2, route=('baseline', 'selective', 'full')[route],
                           dirty_lines=dirty, copied_lines=copied, flushed=copied, tiles=tiles,
                           row_checks=checks, mark_us=marked-begin, copy_flush_us=fenced-marked,
                           update_us=fenced-begin, verify_us=finish-fenced)
        if i < STEPS:
            measurements.append(dict(observation, pair=pair, second=bool(second),
                                     policy='hybrid' if candidate else 'tiles'))
        else:
            transitions.append(observation)
        last = finish
    summary = {name: compare(measurements[k::len(CASES)], paths=True, hybrid=True)
               for k, name in enumerate(CASES)}
    return dict(baseline=full, measurements=measurements, transitions=transitions,
                summary=summary, warmup_pairs=1, measured_pairs=PAIRS, cpu_readback=True,
                device_readbacks=0, gpu_visibility_verified=False, grants=0, flip_allowed=False)


def replay_logs(session, logs, release):
    cache = cache_replay(session, logs, release, publish=True, hybrid=True)
    return dict(hybrid(logs['exit.log'].decode()), cache=cache)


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
