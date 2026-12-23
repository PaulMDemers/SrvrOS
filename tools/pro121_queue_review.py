"""Compare archived five-point observations. Never merge hardware authority across boots."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from intel_display_capture import pro121_retirement
from pro121_efi_continuity import FIRST, RING, SLOT, platform_evidence
from pro121_efi_report import FILES
from pro121_init_report import replay


def review(run, profile):
    if profile not in ('stream', 'compare', 'linear'):
        raise ValueError('expected an EFI-bound five-point profile')
    launch = json.loads((run / 'launch.json').read_text())
    receipt = json.loads((run / 'return.json').read_text())
    release, session = launch['release'], receipt['session']
    if (launch['model'] != 'MacBookPro12,1' or launch['workspace'] != '8adf57e0'
            or receipt['release'] != release or not receipt['boot_id']
            or receipt['boot_id'] == launch['boot_id'] or receipt['status'] != 'consistent'
            or not re.fullmatch(r'session-[0-9a-f]{16}-[0-9a-f]{2}', session)):
        raise ValueError('wrong host, boot or release')
    hashes = json.loads((run / 'workspace-after.json').read_text())
    logs = {name: (run / 'evidence' / session / name).read_bytes() for name in FILES}
    for name, body in logs.items():
        if hashlib.sha256(body).hexdigest() != hashes[f'srvros-work/Logs/{session}/{name}']:
            raise ValueError('archived log changed')
    return review_logs(profile, session, release, receipt['boot_id'], logs)


def review_logs(profile, session, release, boot, logs):
    observed = replay(session, logs, release, **{profile: True})
    platform = platform_evidence(session, logs, release)
    text = logs['boot.log'].decode()
    policy, route = observed['initialization'], observed['routing']
    completion = pro121_retirement(text, observed['wake'])
    # The CPU guard is already closed when the GT survey starts.
    expected = (
        'bcm43602-engines: complete=1 camera_mmio=0 peer_writes=0',
        'pro121-fences: index=0 first=0 end=8704 pitch=10240 y=0',
        'pro121-psr: run_gpu=8704..16127 run_data=8705..16128 span_gpu=8704..12864 '
        'span_data=8705..12865 ownership=none',
        'pro121-fences: complete=1 reason=6 enabled=1 primary=0 entries=1048576 usable=16128 '
        'longest=7423 readers=0 aux=4 maps=4136 retained=0 first=0 span=4160 fenced=1 writes=0 ownership=none',
        'pro121-cpu: result=0 stable=1 tagged=4160 data=0 aperture=0 data_pat=255 aperture_pat=255 '
        'guard_error=0 entered=1 checked=1 closed=1 fenced=1 writes=0 ownership=none',
        'pro121-page: sample=0 valid=11 drift=0 bme=1 pending=0 asls=1 swsci=1',
        'pro121-port: bcs_sealed=1 firmware_excluded=0 peers_excluded=0 grant=0')
    rows = [row for row in text.splitlines() if row.startswith((
        'bcm43602-engines:', 'pro121-fences: index=', 'pro121-psr: run_gpu=',
        'pro121-fences: complete=', 'pro121-cpu: result=',
        'pro121-page: sample=0 ', 'pro121-port:'))]
    if tuple(rows) != expected or route['changed'] or any(s['active'] for s in route['samples']):
        raise ValueError('changed guard, layout or firmware routing')
    stages = list(observed['stages'].values())
    if stages[0]['display'] != ('00000000b0000000', '2560', '1600', '10240'):
        raise ValueError('unexpected inherited panel')
    if any(s != stages[0] for s in stages[1:]):
        raise ValueError('mapping stages differ within this boot')
    before, held, after = route['samples']
    points = observed['blitter']['samples']
    return dict(session=session, release=release, profile=profile, boot=boot,
                mapping=stages[0], state=policy['state'], reservation=policy['reserved_gpu_pages'],
                queue_samples=len(points), route_gaps_us=[held['begin_us'] - before['end_us'],
                                                         after['begin_us'] - held['end_us']],
                audio_master_samples=sum(s['bus_master'] for s in route['samples']),
                dma=platform['dma'], unproven=platform['unproven'], grants=platform['grants'],
                open_obligations=completion['obligations_open'], readers_retired=completion['readers_retired'],
                firmware_excluded=policy['firmware_excluded'], peers_excluded=policy['peers_excluded'],
                mapping_allowed=policy['mapping_allowed'], retirement_allowed=policy['retirement_allowed'])


def compare(rows):
    for field in ('session', 'boot'):
        if len({r[field] for r in rows}) != len(rows):
            raise ValueError('duplicate observation')
    if {r['state'] for r in rows} != {'preserve_disabled', 'preserve_firmware'}:
        raise ValueError('need both stable states')
    for r in rows:
        if (r['reservation'] != [RING, RING + 16] or r['queue_samples'] != 5
                or r['grants'] or r['open_obligations'] != 255 or r['readers_retired']
                or r['mapping_allowed'] or r['retirement_allowed'] or r['firmware_excluded']
                or r['peers_excluded'] or r['dma']['translation']):
            raise ValueError('not the preserved observation contract')
    return dict(boots=rows, same_mapping_records=all(r['mapping'] == rows[0]['mapping'] for r in rows),
                available_pages=RING-FIRST, simultaneous_spares=(RING-FIRST)//SLOT,
                two_slot_shortfall=2*SLOT-(RING-FIRST), grants=0)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stream', 'compare', 'linear'):
        parser.add_argument('--'+name, type=Path)
    args = parser.parse_args()
    print(json.dumps(compare([review(path, name) for name, path in vars(args).items() if path]), indent=2))
