"""Stage or check an unbound Pro private-pair reader survey. No installation."""
import argparse
import json
from pathlib import Path
import re

import hardware_boot as boot
from bcm43602_inventory import inventory
from pro121_cache_trial import checkpoints, require, stage
from pro121_efi_report import FILES, verify_snapshots

VERSION = boot.PRO121_HELD_VERSION


def evidence(text, release, *, pat=False):
    cmd = boot.limine_config(release, boot.PRO121_PAT_VERSION if pat else VERSION).split('cmdline: ')[1].splitlines()[0]
    lines = text.splitlines()
    require([s for s in lines if s.startswith('cmdline:')] == ['cmdline: '+cmd], 'wrong held recipe')
    rows = [s for s in lines if s.startswith('pro121-held:')]
    require(len(rows) == 4 and rows[0] == 'pro121-held: begin holds=6 loans=2 pages=8320 bound=0'
            and rows[2] == 'pro121-held: post=1 passes=2 maps=4136 retained=0 drift=0 hits=0'
            and rows[3] == 'pro121-held: result=1 points=5 returned=6 ring=1 sealed=1 bound=0 retire=0 grants=0',
            'missing hold, post-walk or cleanup evidence')
    match = re.fullmatch(r'pro121-held: start=(\d+) prewake=(\d+) before=(\d+) after=(\d+) released=(\d+)', rows[1])
    require(match, 'missing held timestamps')
    times = list(map(int, match.groups()))
    marks = [re.search(r'begin=(\d+) end=(\d+)$', s) for s in lines if s.startswith('pro121-cache: checkpoint=')]
    cache = checkpoints(text, held=True)
    require(len(marks) == 3 and all(marks) and int(marks[1][2]) <= times[0] < times[1] <
            times[2] < times[3] < times[4] <= int(marks[2][1]), 'reader times outside cache observations')
    anchors = ['pro121-scan-end: checkpoint=1 views=1 completed=2 phase=3 ok=1', rows[0],
               'pro121-gt: enter ', 'pro121-wake: phase=8 ', 'pro121-retire: samples=2 ',
               'pro121-controls: batches=2 ', 'pro121-init: state=', rows[1], rows[2],
               'pro121-cache: checkpoint=2 ', 'pro121-pair: ram_model=1 ',
               'pro121-private: phase=6 ', rows[3]]
    last = -1
    for prefix in anchors:
        loc = [i for i, s in enumerate(lines) if s.startswith(prefix)]
        require(len(loc) == 1 and loc[0] > last, 'misplaced or duplicate '+prefix)
        last = loc[0]
    require(not re.search(r'^pro121-(upload-check|blit|scan-check):', text, re.M), 'unexpected active profile')
    return dict(cache=cache, held_points_us=times, private_walks=6, reader_interval_us=times[3]-times[2],
                continuous_exclusion_proven=False, gpu_visibility_verified=False, flip_allowed=False)


def replay_logs(session, logs, release, *, pat=False):
    from intel_display_capture import pro121_session
    from pro121_exclusion import hdau, observation_gaps, peer_config, routes
    text = verify_snapshots(session, logs, release).decode()
    require(all(logs[n].count(b'pro121-held:') == 4 and logs[n].count(b'pro121-cache:') == 24
                for n in FILES), 'late survey records')
    require(all(logs[n].count(b'pro121-pat:') == (3 if pat else 0) for n in FILES), 'late or unexpected PAT records')
    dma = inventory(text, release, require_pins=True)
    require(not dma['translation'] and not dma['live_allowed'], 'unexpected DMA state')
    data = pro121_session(text, release, require_pair=True, require_retirement=True,
                          require_init=True, require_port=True, held=True, pat=pat)
    report = data['held_survey']
    policy, controls = data['initialization'], data['reset_controls']
    completion, wake = data['retirement_observation'], data['wake']
    disabled = policy['state'] == 'preserve_disabled'
    require(controls['geometry'] == (31 if disabled else 15) and controls['quiescent'] == disabled
            and all(not (word & 65535) for word in controls['samples'][0][:5])
            and controls['samples'][0][5] == 0, 'unqualified controls')
    times = report['held_points_us']
    route = routes(text, wake, data['blitter_sequence'])
    peers = peer_config(text, dma['requesters']['functions'], hdau(text))
    gaps = observation_gaps(route, peers)
    start = route['wake_begin']
    require(times[0] <= start+route['samples'][0]['begin_us'] <= start+route['samples'][0]['end_us']
            <= times[1] <= start < times[2] < times[3] <= start+controls['begin_us']
            < route['wake_end'] <= peers['samples'][-1]['end'] <= times[4], 'inconsistent survey clocks')
    require(completion['elapsed_us'] <= report['reader_interval_us'] <= wake['elapsed_us']
            <= times[4]-times[1], 'reader interval disagrees with wake')
    require(not (data['scanout_ownership'] or data['private_ram']['gpu_bound'] or
                 completion['readers_retired'] or completion['invalidation_issued'] or
                 policy['mapping_allowed'] or policy['retirement_allowed'] or
                 policy['firmware_excluded'] or policy['peers_excluded'] or
                 data['shared_page']['reuse_allowed']), 'unexpected authorization')
    return dict(report, queue_policy=policy, observation_gaps=gaps, readers_retired=False, wake_us=wake['elapsed_us'],
                completion_us=completion['elapsed_us'], open_obligations=completion['obligations_open'])


def replay(folder, release):
    return replay_logs(folder.name, {n: (folder/n).read_bytes() for n in FILES}, release)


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
