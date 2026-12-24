"""Stage or replay whole-tile versus selective CPU update paths."""
import argparse
import json
import re
import subprocess
from pathlib import Path

from pro121_balance_trial import CASES, STEPS, balanced, compare
from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_efi_report import FILES

VERSION = boot.PRO121_PATHS_VERSION


def host_summary(text):
    rows = [line for line in text.splitlines() if line.startswith('host-paths:')]
    require(len(rows) == STEPS and text.splitlines()[-1].startswith('Pro12,1 private RAM PASS '),
            'incomplete host benchmark')
    measurements = []
    for i, row in enumerate(rows):
        sweep, k = divmod(i, len(CASES))
        pair, second = divmod(sweep, 2)
        precise = (0, 1, 1, 0)[sweep % 4]
        match = re.fullmatch(rf'host-paths: {i} {precise} (\d+) (\d+) (\d+)', row)
        require(match, 'host order or policy mismatch')
        mark, update, verify = map(int, match.groups())
        require(mark <= update and verify and update+verify <= 250000, 'invalid host timing')
        measurements.append(dict(pair=pair, second=bool(second), case=CASES[k], slot=k%2,
                                 policy='lines' if precise else 'tiles', mark_us=mark,
                                 copy_flush_us=update-mark, update_us=update, verify_us=verify))
    summary = {case: compare(measurements[k::len(CASES)], paths=True) for k, case in enumerate(CASES)}
    return dict(scope='Linux process RAM with synthetic guards', measurements=measurements,
                summary=summary, grants=0, flip_allowed=False)


def replay_logs(session, logs, release):
    cache = cache_replay(session, logs, release, publish=True, paths=True)
    return dict(balanced(logs['exit.log'].decode(), paths=True), cache=cache)


def replay(folder, release):
    return replay_logs(folder.name, {name: (folder/name).read_bytes() for name in FILES}, release)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--host', action='store_true')
    group.add_argument('--stage', action='store_true')
    group.add_argument('--replay', nargs=2, metavar=('SESSION_DIRECTORY', 'RELEASE'))
    args = parser.parse_args()
    if args.host:
        text = subprocess.check_output([boot.ROOT/'build/tests/pro121-paths', '--timing'], text=True)
        print(json.dumps(host_summary(text), indent=2))
    elif args.stage:
        print(stage(VERSION))
    else:
        print(json.dumps(replay(Path(args.replay[0]), args.replay[1]), indent=2))
