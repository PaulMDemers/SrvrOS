"""Decode a tiles-first replay and paired near-full Pro framebuffer updates."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_damage import STEPS, fixture
from pro121_damage_trial import decode, verify_early as check_prefix
from pro121_efi_report import FILES
from pro121_shapes import CASES, LEVELS, ROUNDS, SHAPES, START, TABLE, TOTAL, regions, render, schedule

VERSION = boot.PRO121_SHAPES_VERSION
EARLY = b'pro121-shapes-log: early capacity=262144'
HEADER = 'pro121-shapes: complete=1 steps=2234 recorded=625 first=tiles cases=40 rounds=6 device_reads=0 grants=0'


def verify_early(data):
    check_prefix(data, EARLY)
    limits = re.findall(rb'^workspace-log: snapshot=.* tail_limit=(\d+)$', data, re.M)
    require(limits and set(limits) == {b'262144'} and len(data) <= 262144, 'invalid shapes log capacity')


def plan():
    require(TABLE.read_text() == render(), 'inconsistent matched trace')
    groups = fixture() + [part for i in range(CASES) for part in (regions(i), ())]
    order = [(n, sweep == 1) for sweep in range(2) for n in range(STEPS)]
    order.extend((STEPS+2*case+slot, hybrid) for _, case, _, hybrid, slot in schedule())
    order.extend(((STEPS-2, False), (STEPS-1, False)))
    require(len(order) == TOTAL, 'unexpected shape count')
    return groups, order


def compare(samples):
    # Include both slots in every paired difference. Verification of the
    # synthetic pixels and source generation are outside the timed update.
    cases = [[] for _ in range(CASES)]
    for offset, (repeat, case, second, hybrid, slot) in enumerate(schedule()):
        if second or slot:
            continue
        start = START+offset
        a, b, c, d = samples[start:start+4]
        h, t = ((a, b), (c, d)) if hybrid else ((c, d), (a, b))
        require(len(cases[case]) == repeat and all(x['tiles'] == a['tiles'] for x in (b, c, d)),
                'unmatched comparison')
        hu, tu = (sum(s['update_us'] for s in pair) for pair in (h, t))
        cases[case].append(dict(first='hybrid' if hybrid else 'tiles', step=start, hybrid_us=hu,
                                tiles_us=tu, tiles_saved_us=hu-tu, lines=h[0]['lines'], tiles=a['tiles']))

    table = {name: [] for name in SHAPES}
    for case, rows in enumerate(cases):
        level, geometry = divmod(case, len(SHAPES))
        delta = [r['tiles_saved_us'] for r in rows]
        by_first = {policy: [r['tiles_saved_us'] for r in rows if r['first'] == policy]
                    for policy in ('tiles', 'hybrid')}
        require(all(len(v) == ROUNDS//2 for v in by_first.values()), 'unbalanced orders')
        medians = {key: median(values) for key, values in by_first.items()}
        wins = sum(d > 0 for d in delta)
        if LEVELS[level] == 160 and geometry < 2:
            result = 'already_whole'
        elif wins >= 5 and min(medians.values()) > 0:
            result = 'tiles'
        elif sum(d < 0 for d in delta) >= 5 and max(medians.values()) < 0:
            result = 'selective'
        else:
            result = 'mixed'
        table[SHAPES[geometry]].append(dict(screen_pct=LEVELS[level]*100/160,
            tile_density_pct=100*rows[0]['lines']/(64*rows[0]['tiles']), tiles_wins=wins,
            median_tiles_saved_us=median(delta), median_by_first_us=medians, result=result, pairs=rows))

    # Only report a tested suffix. A reversal at any higher coverage breaks it.
    candidates = {}
    for name, levels in table.items():
        candidate = None
        for row in reversed(levels):
            if row['result'] == 'already_whole':
                continue
            if row['result'] != 'tiles':
                break
            candidate = row['screen_pct']
        candidates[name] = candidate
    return dict(by_shape=table, candidate_whole_from_pct=candidates, policy_changed=False)


def shapes(text):
    data = decode(text, HEADER, *plan())
    return dict(data, matched=compare(data['measurements']))


def replay_logs(session, logs, release):
    for name in FILES:
        verify_early(logs[name])
    cache = cache_replay(session, logs, release, publish=True, shapes=True)
    return dict(shapes(logs['exit.log'].decode()), cache=cache)


def replay(folder, release):
    return replay_logs(folder.name, {name: (folder/name).read_bytes() for name in FILES}, release)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--stage', action='store_true')
    group.add_argument('--replay', nargs=2, metavar=('SESSION_DIRECTORY', 'RELEASE'))
    args = parser.parse_args()
    if args.stage:
        plan()
        print(stage(VERSION))
    else:
        print(json.dumps(replay(Path(args.replay[0]), args.replay[1]), indent=2))
