"""Offline coverage audit for Pro12,1 observer sessions. Never grants ownership."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from bcm43602_inventory import inventory
from bcm43602_requesters import bdf
from intel_display_capture import pro121_session
from pro121_cycle import verify_exit

PRE_SEAL = '4f863d030184a82a'
FILES = ('boot.log', 'session-a.log', 'exit.log')
ORDER = ('bcm43602-dma: observed=', 'bcm43602-pin: installed=',
         'bcm43602-engines: complete=', 'pro121-gt: fw=', 'pro121-wake: phase=',
         'pro121-init: state=', 'intel-boot-claim:', 'bcm43602-owners:',
         'bcm43602-pin: held=', 'bcm43602-peers:', 'workspace-log: snapshot=boot.log ')


def coverage(dma, audio=None):
    pci = dma['requesters']
    rows = pci['functions']
    engines = {bdf(v['rid']): v for v in dma['audit']['inherited'].values() if v['samples']}
    activity = {k: v['activity'] for k, v in engines.items()}
    if audio:
        status = audio['summary']
        activity['00:03.0'] = 'enabled_or_busy' if status['run'] or status['dma'] else 'no_run_bits'
    # Use the union so that a change at either end cannot hide a requester.
    masters = sorted(set(pci['early_enabled']) | set(pci['late_enabled']))
    bridges = [k for k in masters if rows[k]['bridge']]
    others = [k for k in masters if k not in bridges]
    return dict(unit=dma['unit'], gsts=dma['gsts'], translation=dma['translation'],
                root_present=dma['root_present'], bridges=bridges, other_functions=others,
                no_engine_samples=[k for k in others if k not in activity],
                sampled_activity=activity,
                pending_unavailable=[k for k, v in engines.items() if v['pending'] == 2],
                display_audio_command=[rows['00:03.0'][s] for s in ('early', 'late')],
                command_changes={k: [v['early'], v['late']] for k, v in rows.items()
                                 if v['early'] != v['late']})


def receipt(folder, release):
    if not re.fullmatch(r'session-[0-9a-f]{16}-[0-9]{2}', folder.name):
        raise ValueError('invalid session directory')
    manifest = json.loads((folder.parent / 'collection.json').read_text())
    rows = [v for v in manifest['sessions'] if v['session'] == folder.name]
    if len(rows) != 1 or rows[0]['releases'] != [release] or set(rows[0]['files']) != set(FILES):
        raise ValueError('ambiguous session, release or snapshots')
    previous = b''
    for i, name in enumerate(FILES):
        data = (folder / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != rows[0]['files'][name] or not data.startswith(previous):
            raise ValueError(f'changed or non-cumulative {name}')
        text = data.decode()
        if (re.findall(r'^workspace-log: directory=/work/srvros-work/Logs/(\S+)', text, re.M)
                != [folder.name] or re.findall(r'^workspace-log: snapshot=(\S+)', text, re.M)
                != list(FILES[:i+1])):
            raise ValueError(f'mixed session or snapshot order in {name}')
        previous = data
    return text


def routes(text, wake, bcs):
    """Validate wake-relative timing and retain differences as evidence."""
    lines = [s for s in text.splitlines() if s.startswith('pro121-route:')]
    if len(lines) != 4:
        raise ValueError('incomplete Pro firmware routing report')
    header = re.fullmatch(r'pro121-route: samples=3 released=1 wake_begin=(\d+) wake_end=(\d+) '
                          r'writes=0 ownership=0 retirement=0', lines[0])
    if not header:
        raise ValueError('invalid Pro route summary')
    start, stop = map(int, header.groups())
    if not start or stop-start != wake['elapsed_us']:
        raise ValueError('route and wake intervals disagree')
    fields = 'cmd bar_assigned bar_changed aude acpi pmcon smi_en smi_sts swsci active parm_nonzero parm_changed delay'.split()
    limits = [65534, 1, 1, 254, 254, 65534, 0xfffffffe, 0xfffffffe, 0xffffffff, 63, 1, 1, 0xffffffff]
    samples = []
    for i, line in enumerate(lines[1:]):
        match = re.fullmatch(fr'pro121-route: phase={i} begin=(\d+) end=(\d+) hdau=160c8086 subsystem=013f106b'
                             + ''.join(fr' {k}=(\d+)' for k in fields), line)
        if not match:
            raise ValueError('unexpected Pro display audio sample')
        begin, end, *values = map(int, match.groups())
        if (not begin or not 0 <= end-begin <= 1000 or
                (i == 0 and end > start) or (i == 2 and begin < stop) or
                (i == 1 and not start+bcs['samples'][-1]['end_us'] <= begin <= end <= stop)):
            raise ValueError('misplaced Pro route sample')
        row = dict(zip(fields, values))
        if (any(x > limit for x, limit in zip(values, limits)) or not row['acpi'] & 128 or
                (not i and (row['bar_changed'] or row['parm_changed'])) or
                (i and not row['parm_changed'] and row['parm_nonzero'] != samples[0]['parm_nonzero'])):
            raise ValueError('invalid Pro route fields')
        row.update(begin_us=begin-start, end_us=end-start, audio_enabled=bool(row['aude'] & 32),
                   bus_master=bool(row['cmd'] & 4), gsse=bool(row['swsci'] & 1))
        samples.append(row)
    return dict(wake_begin=start, wake_end=stop, samples=samples,
                changed=[k for k in fields if any(s[k] != samples[0][k] for s in samples)],
                ownership_verified=False, retirement_allowed=False)


def hdau(text):
    """Decode configuration only. Buffer addresses are never dereferenced."""
    lines = iter(s for s in text.splitlines() if s.startswith('pro121-hdau:'))

    def take(prefix, fields):
        keys = fields.split()
        match = re.fullmatch('pro121-hdau: ' + prefix + ''.join(fr' {k}=(\d+)' for k in keys),
                             next(lines, ''))
        if not match:
            raise ValueError('missing or malformed display audio sample')
        return dict(zip(keys, map(int, match.groups())))

    summary = take('complete=1 reason=0 maps=1 retired=1 samples=2',
                   'reads begin end stable run dma writes followed grant')
    post = re.findall(r'^pro121-route: phase=2 begin=\d+ end=(\d+) ', text, re.M)
    if (len(post) != 1 or summary['begin'] < int(post[0]) or
            not 0 < summary['end']-summary['begin'] <= 200000 or
            any(summary[k] for k in ('writes', 'followed', 'grant'))):
        raise ValueError('unsafe display audio receipt')
    samples = []
    dma = run = 0
    for i in range(2):
        row = take(f'pass={i}', 'gcap gctl intctl corb corbctl rirb rirbctl position')
        gcap = row['gcap']
        count = (gcap >> 12) + ((gcap >> 8) & 15) + ((gcap >> 3) & 31)
        if (not 1 <= count <= 8 or gcap & 6 == 6 or (i and gcap != samples[0]['gcap']) or
                row['gctl'] >= 0xffffffff or row['intctl'] >= 0xffffffff or
                max(row['corbctl'], row['rirbctl']) >= 255):
            raise ValueError('invalid display audio topology')
        streams = []
        for j in range(count):
            stream = take(f'pass={i} stream={j}', 'ctl cbl lvi bdl')
            if (stream['ctl'] >> 16 >= 255 or stream['ctl'] & 65535 == 65535 or
                    stream['cbl'] >= 0xffffffff or stream['lvi'] >= 65535):
                raise ValueError('invalid stream descriptor')
            if stream['ctl'] & 2:
                run |= 1 << j
            streams.append(stream)
        bases = dict(corb=row['corb'], rirb=row['rirb'], position=row['position'] & ~1)
        bases.update({f'bdl{j}': s['bdl'] for j, s in enumerate(streams)})
        if (row['position'] & 0xffffffff == 0xffffffff or
                any(v >> 32 >= 0xffffffff or v & 0xffffffff == 0xffffffff for v in bases.values())):
            raise ValueError('invalid DMA base')
        dma |= (row['corbctl'] & 2) >> 1 | (row['rirbctl'] & 2) | (row['position'] & 1) << 2
        row.update(streams=streams, configured={k: v for k, v in bases.items() if v})
        samples.append(row)
    if (next(lines, None) is not None or summary['reads'] != 2*(11+6*count) or
            summary['stable'] != int(samples[0] == samples[1]) or
            summary['run'] != run or summary['dma'] != dma):
        raise ValueError('inconsistent display audio summary')
    return dict(summary=summary, samples=samples, ownership_verified=False, dma_retired=False)


# Camera, Thunderbolt NHI, their bridge paths, then integrated functions.
# Bridge bus numbers come from the independent PCI topology capture.
PEER_IDS = {'02:00.0': 0x157014e4, '07:00.0': 0,
            '00:1c.1': None, '00:1c.4': None, '05:00.0': None, '06:00.0': None,
            '00:00.0': 0x013f106b, '00:15.0': 0x9ce08086, '00:15.4': 0x9ce68086,
            '00:16.0': 0x72708086, '00:1f.0': 0x72708086, '00:1f.6': 0x72708086}


def peer_config(text, functions, audio):
    lines = iter(s for s in text.splitlines() if s.startswith('pro121-peer:'))
    route_end = re.findall(r'^pro121-route: phase=2 begin=\d+ end=(\d+) ', text, re.M)
    if len(route_end) != 1:
        raise ValueError('missing post-wake timing')
    samples = []
    for i in range(2):
        header = re.fullmatch(fr'pro121-peer: pass={i} begin=(\d+) end=(\d+) count=12 writes=0 mmio=0 grant=0',
                              next(lines, ''))
        if not header:
            raise ValueError('missing PCI pass')
        begin, end = map(int, header.groups())
        if (not 0 < end-begin <= 200000 or
                (not i and not int(route_end[0]) <= begin < end <= audio['summary']['begin']) or
                (i and begin < audio['summary']['end'])):
            raise ValueError('invalid PCI pass timing')
        rows = {}
        for name, subsystem in PEER_IDS.items():
            match = re.fullmatch(r'pro121-peer: rid=(\d+) valid=1 sub_or_buses=(\d+) cmd=(\d+) pm=([0-4]) '
                                 r'pending=([012]) training=([012]) msi=([012]) msix=([012]) masked=([012])',
                                 next(lines, ''))
            if not match:
                raise ValueError(f'missing or invalid PCI configuration for {name}')
            rid, resource, cmd, pm, pending, training, msi, msix, masked = map(int, match.groups())
            ref = functions[name]
            if (bdf(rid) != name or resource != (ref['buses'] if subsystem is None else subsystem)
                    or cmd >= 65535 or (msix == 2) != (masked == 2)):
                raise ValueError(f'unexpected PCI identity or fields for {name}')
            def bit(value):
                return None if value == 2 else bool(value)
            rows[name] = dict(command=cmd, bus_master=bool(cmd & 4), power=None if pm == 4 else pm,
                              transactions_pending=bit(pending), link_training=bit(training),
                              msi=bit(msi), msix=bit(msix), function_mask=bit(masked))
        samples.append(dict(begin=begin, end=end, functions=rows))
    if next(lines, None) is not None:
        raise ValueError('extra PCI evidence')
    a, b = [s['functions'] for s in samples]
    return dict(samples=samples, changed=[k for k in a if a[k] != b[k]],
                command_changes=[k for k in a if len({functions[k]['early'], a[k]['command'],
                                                       b[k]['command'], functions[k]['late']}) > 1],
                engine_activity_verified=False, peer_exclusion=False)


def observation_gaps(route, config):
    """Treat each entire sweep as observed, even though reads are sequential."""
    start, stop = route['wake_begin'], route['wake_end']
    before, held, after = [(start + r['begin_us'], start + r['end_us'])
                           for r in route['samples']]
    first, last = [(r['begin'], r['end']) for r in config['samples']]
    if not (0 < before[0] <= before[1] <= start <= held[0] <= held[1] <= stop
            <= after[0] <= after[1] <= first[0] < first[1] <= last[0] < last[1]):
        raise ValueError('inconsistent route and PCI clocks')
    return dict(route_gaps_us=[held[0] - before[1], after[0] - held[1]],
                wake_before_held_sample_us=held[0] - start,
                final_route_to_first_pci_us=first[0] - after[1],
                pci_gap_us=last[0] - first[1],
                continuous_exclusion_proven=False)


def audit(folder, release, require_routes=False, require_hdau=False, require_peers=False):
    text = receipt(folder, release)
    verify_exit(text)
    if tuple(p for line in text.splitlines() for p in ORDER if line.startswith(p)) != ORDER:
        raise ValueError('missing, repeated or reordered observer phases')
    report = pro121_session(text, release, require_init=True, require_port=release != PRE_SEAL)
    init = report['initialization']
    if release == PRE_SEAL and init.get('bcs_software_sealed'):
        raise ValueError('unexpected seal on historical release')
    gt = report['gt_observation']
    traffic = report['traffic_observation']
    route = None
    dma = inventory(text, release, require_pins=True)
    peers = require_peers or 'pro121-peer:' in text
    audio = hdau(text) if peers or require_hdau or 'pro121-hdau:' in text else None
    if audio or require_routes or 'pro121-route:' in text:
        route = routes(text, report['wake'], report['blitter_sequence'])
    config = peer_config(text, dma['requesters']['functions'], audio) if peers else None
    return dict(observation_gaps=observation_gaps(route, config) if peers else None,
                peer_config=config, display_audio=audio, routes=route, session=folder.name, release=release, state=init['state'],
                software_sealed=init.get('bcs_software_sealed', False),
                sampled_fields=gt['sampled_fields'], nonzero_fields=gt['nonzero_fields'],
                swsci=gt['swsci_low16'], widi_open=[s['widi_open'] for s in traffic['samples']],
                peers=coverage(dma, audio),
                missing=['continuous firmware exclusion', 'display audio exclusion',
                         'peer destination isolation', 'peer write retirement'],
                native_retirement_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--require-peers', action='store_true')
    parser.add_argument('--require-hdau', action='store_true')
    parser.add_argument('--require-routes', action='store_true')
    parser.add_argument('--release', required=True)
    parser.add_argument('sessions', type=Path, nargs='+')
    args = parser.parse_args()
    if len({p.name for p in args.sessions}) != len(args.sessions):
        parser.error('duplicate session')
    print(json.dumps([audit(p, args.release, args.require_routes, args.require_hdau, args.require_peers) for p in args.sessions], indent=2))
