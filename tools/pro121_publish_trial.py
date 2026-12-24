"""Stage or replay CPU-only publication to two unbound Broadwell surfaces."""
import argparse
import json
from pathlib import Path
import re

from pro121_cache_trial import boot, replay_logs as cache_replay, require, stage
from pro121_efi_report import FILES

VERSION = boot.PRO121_PUBLISH_VERSION


def publication(text):
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith('pro121-publish:')]
    require(len(rows) == 13, 'incomplete publication')
    first = lines.index(rows[0])
    require(first and lines[first-1].startswith('pro121-private: phase=6 reason=0 ') and
            lines[first:first+13] == rows and lines[first+13:first+14] ==
            ['pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0'], 'publication order')
    header = re.fullmatch(r'pro121-publish: complete=1 runs=12 primary=4000 flags_and=(\d+) '
                          r'flags_or=(\d+) line=64 device_reads=0 grants=0', rows[0])
    require(header, 'invalid publication summary')
    common, union = map(int, header.groups())
    require(common & 1 and common & union == common and union < 4096, 'invalid primary flags')
    boundaries = re.findall(r'^pro121-cache: checkpoint=([01]) .*? begin=(\d+) end=(\d+)$', text, re.M)
    require([n for n, _, _ in boundaries] == ['0', '1'], 'missing cache boundaries')
    last, limit = int(boundaries[0][2]), int(boundaries[1][1])
    tests = []
    for i, line in enumerate(rows[1:]):
        band, generation = divmod(i, 2)
        m = re.fullmatch(rf'pro121-publish: band={band} pass={generation} lines=(\d+) pixels=(\d+) '
                         r'padding=(\d+) begin=(\d+) filled=(\d+) flushed=(\d+) end=(\d+)', line)
        require(m, 'malformed publication pass')
        count, pixels, padding, begin, filled, flushed, end = map(int, m.groups())
        tail = band % 3 == 2
        require((pixels, padding) == ((1228800, 163840) if tail else (1433600, 0)) and
                count*16 == pixels+padding, 'incomplete image or tail')
        require(last <= begin < filled < flushed < end <= min(limit, begin+250000),
                'outside publication interval')
        tests.append(dict(slot=band//3, band=band%3, generation=generation, lines=count, pixels=pixels,
                          padding_words=padding, fill_us=filled-begin, flush_us=flushed-filled,
                          verify_us=end-flushed))
        last = end
    return dict(primary_flags_and=common, primary_flags_or=union, tests=tests,
                cpu_readback=True, device_readbacks=0, display_policy_verified=False,
                gpu_visibility_verified=False, grants=0, flip_allowed=False)


def replay_logs(session, logs, release):
    cache = cache_replay(session, logs, release, publish=True)
    return dict(publication(logs['exit.log'].decode()), cache=cache)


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
