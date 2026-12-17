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


def coverage(dma):
    pci = dma['requesters']
    rows = pci['functions']
    engines = {bdf(v['rid']): v for v in dma['audit']['inherited'].values() if v['samples']}
    # Use the union so that a change at either end cannot hide a requester.
    masters = sorted(set(pci['early_enabled']) | set(pci['late_enabled']))
    bridges = [k for k in masters if rows[k]['bridge']]
    others = [k for k in masters if k not in bridges]
    return dict(unit=dma['unit'], gsts=dma['gsts'], translation=dma['translation'],
                root_present=dma['root_present'], bridges=bridges, other_functions=others,
                no_engine_samples=[k for k in others if k not in engines],
                sampled_activity={k: v['activity'] for k, v in engines.items()},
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


def audit(folder, release):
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
    return dict(session=folder.name, release=release, state=init['state'],
                software_sealed=init.get('bcs_software_sealed', False),
                sampled_fields=gt['sampled_fields'], nonzero_fields=gt['nonzero_fields'],
                swsci=gt['swsci_low16'], widi_open=[s['widi_open'] for s in traffic['samples']],
                peers=coverage(inventory(text, release, require_pins=True)),
                missing=['continuous firmware exclusion', 'display audio exclusion',
                         'peer destination isolation', 'peer write retirement'],
                native_retirement_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('sessions', type=Path, nargs='+')
    args = parser.parse_args()
    if len({p.name for p in args.sessions}) != len(args.sessions):
        parser.error('duplicate session')
    print(json.dumps([audit(p, args.release) for p in args.sessions], indent=2))
