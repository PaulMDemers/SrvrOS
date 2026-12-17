"""Validate the pre-init RAM lease independently of the later VM desktop."""
import argparse
import json
from pathlib import Path
import re


def verify(text, *, vm=False, queued=False):
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith(('pro112-client:', 'pro112-broker:', 'pro112-broker-end:'))]
    if len(rows) != 3 or rows[0] != 'pro112-client: frames=180 moves=179 reaped=1 errors=0':
        raise ValueError('Incomplete or ambiguous RAM client session')
    match = re.fullmatch(r'pro112-broker: v=1 vm=(\d) prepared=1 excluded=1 pid=([1-9]\d*) begins=1 '
                         r'damage=(\d+) frames=180 tiles=(\d+) audits=8 ends=1 fault=0', rows[1])
    if not match:
        raise ValueError('Missing ownership or frame proof')
    guest, pid, damage, tiles = map(int, match.groups())
    if guest != int(vm) or not damage or not 2*5175+178 <= tiles <= 180*5175:
        raise ValueError('Unexpected environment or damage accounting')
    if rows[2] != ('pro112-broker-end: exited=1 status=0 clean=1 stale_denied=1 '
                   'staging_free=1 freed=1 gpu_writes=0'):
        raise ValueError('RAM broker did not retire cleanly')
    extra = {}
    if queued:
        proof = [s for s in lines if s.startswith('pro112-queue:')]
        clean = [s for s in lines if s.startswith('pro112-queue-end:')]
        m = re.fullmatch(r'pro112-queue: ready=1 unique=(\d+) replay=300 native=' + str(int(not vm)),
                         proof[0]) if len(proof)==1 else None
        if not m or not 1 <= int(m[1]) <= 98304 or not lines.index(rows[0]) < lines.index(proof[0]) < lines.index(rows[1]):
            raise ValueError('Incomplete queue or unsafe handoff')
        if vm and clean != ['pro112-queue-end: freed=1']:
            raise ValueError('Missing VM queue cleanup')
        extra = dict(unique=int(m[1]), replay=300)
    return dict(**extra, vm=vm, pid=pid, damage=damage, tiles=tiles, frames=180, moves=179,
                reaped=1, audits=8, staging_pages=5063, pair_pages=10350, clean=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    boot, final = [(args.session/name).read_text() for name in ('boot.log','exit.log')]
    result = verify(boot)
    if result != verify(final) or 'retina-trial: desktop returned=0' not in final.splitlines():
        raise ValueError('Mismatched native snapshots or unexpected interactive desktop')
    print(json.dumps(result, indent=2))
