"""Prepare or replay the held-pair Broadwell PAT observation. No installation."""
import argparse
import json
from pathlib import Path
import re

from pro121_cache_trial import boot, require, stage
from pro121_efi_report import FILES
from pro121_held_trial import replay_logs

VERSION = boot.PRO121_PAT_VERSION


def observation(text, data):
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith('pro121-pat:')]
    require(len(rows) == 3 and rows[0] ==
            'pro121-pat: views=2 windows=2 reads=8 refused=0 complete=1 index=3 writes=0 grants=0',
            'incomplete PAT observation')
    first = lines.index(rows[0])
    require(first and lines[first-1].startswith('pro121-controls: pass=1 ') and
            lines[first:first+3] == rows and lines[first+3:first+4] == ['pro121-time: samples=6 complete=1'],
            'misplaced PAT report')
    held = data['held_survey']
    require(3 in held['cache']['strict_uc_indices'] and 3 in held['cache']['effective_uc_indices'],
            'PAT page lacks strict CPU UC coverage')
    starts = re.findall(r'^pro121-route: samples=3 released=1 wake_begin=(\d+) ', text, re.M)
    require(len(starts) == 1, 'missing wake origin')
    origin = int(starts[0])
    windows = []
    for n, row in enumerate(rows[1:]):
        matched = re.fullmatch(rf'pro121-pat: n={n} begin=(\d+) end=(\d+) low=(\d+) high=(\d+) '
                               r'high2=(\d+) low2=(\d+)', row)
        require(matched, 'malformed PAT observation')
        begin, end, lo, hi, hi2, lo2 = map(int, matched.groups())
        require(0 < end-begin <= 1000 and 0 < begin-origin <= 200000 and
                (lo, hi) == (lo2, hi2) and 0 < (lo | hi) < 1 << 32 and not (lo | hi) & 0xc0c0c0c0,
                'invalid PAT width, reserved bits, unstable value or timing')
        windows.append(dict(begin=begin, end=end, low=lo, high=hi))
    a, b = windows
    require(a['low'] == b['low'] and a['high'] == b['high'], 'PAT changed between windows')
    require(origin+data['blitter_sequence']['samples'][3]['end_us'] <= a['begin'] <
            a['end'] <= held['held_points_us'][2] < held['held_points_us'][3] <=
            origin+data['reset_controls']['end_us'] <= b['begin'] < b['end'] <=
            origin+data['engine_timeline']['quiet'][0]['start_us'], 'PAT outside reader boundaries')
    entries = []
    for index, byte in enumerate((lo | (hi << 32)).to_bytes(8, 'little')):
        entries.append(dict(index=index, raw=byte, type=('UC', 'WC', 'WT', 'WB')[byte & 3],
                            target_bits=(byte >> 2) & 3, age_bits=byte >> 4))
    return dict(windows=windows, entries=entries, cpu_index=3, reads=8, writes=0, atomic=False,
                ggtt_selection_verified=False, visibility_proven=False, grants=0)


def replay(folder, release):
    return replay_logs(folder.name, {name: (folder/name).read_bytes() for name in FILES}, release, pat=True)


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
