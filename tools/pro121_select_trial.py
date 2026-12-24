"""Stage or replay selective CPU flushing on the unbound Pro pair."""
import argparse
import json
from pathlib import Path
import re

from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_efi_report import FILES
from pro121_publish_trial import publication

VERSION = boot.PRO121_SELECT_VERSION
CASES = ('cursor', 'cursor_edges', 'seams', 'drag', 'reversal', 'catch_up', 'unchanged',
         'full', 'full_catch_up')


def coverage(*, include_rows=False):
    """Independent logical row unions, with slot-local catch-up after missed updates."""
    cursor = (119, 551, 24, 24)
    old = (421, 517, 800, 608)
    new = (672, 631, 800, 608)
    reverse = (391, 493, 800, 608)
    updates = [[cursor], [cursor, (135, 563, 24, 24), (2551, 1590, 24, 24)],
               [(15, 1119, 2, 2), (0, 0, 1, 1), (2559, 1599, 1, 1)],
               [old, new], [new, reverse, reverse], [], [], [(0, 0, 2560, 1600)], []]
    pending = [[], []]
    counts = []
    for i, boxes in enumerate(updates):
        for slot in pending:
            slot.extend(boxes)
        active = pending[i % 2]
        def blocks(w, h):
            rows = [0]*(1600//h)
            for x, y, width, height in active:
                mask = (1 << ((min(x+width, 2560)+w-1)//w)) - (1 << (x//w))
                for j in range(y//h, (min(y+height, 1600)+h-1)//h):
                    rows[j] |= mask
            return sum(row.bit_count() for row in rows)
        counts.append((blocks(16, 1), blocks(128, 8)) + ((blocks(2560, 8),) if include_rows else ()))
        active.clear()
    return counts


def selective(text):
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith('pro121-select:')]
    require(len(rows) == 19 and rows[0] ==
            'pro121-select: complete=1 steps=18 device_reads=0 grants=0', 'incomplete selective receipt')
    first = lines.index(rows[0])
    require(first and lines[first-1].startswith('pro121-private: phase=6 reason=0 ') and
            lines[first:first+19] == rows and first+19 < len(lines) and
            lines[first+19].startswith('pro121-publish: complete=1 '), 'misplaced selective receipt')
    # The enclosing full-image receipt still has to satisfy its original checks.
    full = publication('\n'.join(lines[:first]+lines[first+19:]))
    require(full['primary_flags_and'] == full['primary_flags_or'] == 1, 'unexpected primary flags')
    previous = re.findall(r'^pro121-publish: band=5 pass=1 .* end=(\d+)$', text, re.M)
    next_check = re.findall(r'^pro121-cache: checkpoint=1 .* begin=(\d+) end=', text, re.M)
    require(len(previous) == len(next_check) == 1, 'missing timing boundaries')
    last, limit = int(previous[0]), int(next_check[0])
    counts = coverage()
    measurements = []
    for i, line in enumerate(rows[1:]):
        mode, k = divmod(i, len(CASES))
        count, tiles = counts[k]
        flushed = count if mode else tiles*64
        match = re.fullmatch(rf'pro121-select: step={i} slot={k%2} lines={count} tiles={tiles} '
                             rf'flushed={flushed} begin=(\d+) marked=(\d+) filled=(\d+) fenced=(\d+) end=(\d+)', line)
        require(match, 'incorrect slot, order or dirty coverage')
        begin, marked, filled, fenced, end = map(int, match.groups())
        require(last <= begin <= marked <= filled <= fenced < end <= min(limit, begin+250000),
                'invalid selective timing')
        measurements.append(dict(case=CASES[k], slot=k % 2, policy='lines' if mode else 'tiles',
                                 dirty_lines=count, tiles=tiles, flushed=flushed, mark_us=marked-begin,
                                 fill_us=filled-marked, flush_us=fenced-filled, update_us=fenced-begin,
                                 verify_us=end-fenced))
        last = end
    return dict(baseline=full, measurements=measurements, cpu_readback=True,
                device_readbacks=0, gpu_visibility_verified=False, grants=0, flip_allowed=False)


def replay_logs(session, logs, release):
    cache = cache_replay(session, logs, release, publish=True, selective=True)
    return dict(selective(logs['exit.log'].decode()), cache=cache)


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
