"""Verify one Pro11,2 wake and report ring state without inferring ownership."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
import pro112_route

BASES = (0x2000, 0x12000, 0x1a000, 0x22000)
OFFSETS = [b+i for b in BASES for i in (0x30, 0x34, 0x38, 0x3c)]
OFFSETS += [0x4030, 0x2209c, 0x22074, 0x220c0, 0x22110, 0x22140]
HEADER = ('pro112-wake: v=1 ok=1 before=1 after=1 writes=2 ack=1 samples=2 stable=1 released=1 '
          'mapped=8 retired=8 clean=1 engine_writes=0 ownership=0')
RECIPE = (r'srvros\.storage=ram srvros\.workspace-volume=[0-9a-f]{8} srvros\.trackpad=gestures '
          r'srvros\.desktop=retina-trial srvros\.desktop-release=[0-9a-f]{16} '
          r'srvros\.vtd-window=pro112-no-read srvros\.pro112-wake=once')


def observation(boot, final):
    def records(text):
        return [x for x in text.splitlines() if x.startswith(('pro112-wake', 'pro112-engine'))]
    rows = records(boot)
    require(len(rows) == 46 and rows == records(final) and rows[0] == HEADER, 'wake handback')
    require(boot.index('pro112-fw-word: phase=1 index=12 ') < boot.index(HEADER) and
            final.index(rows[-1]) < final.index('pro112-gt-auto:'), 'wake order')
    m = re.fullmatch(r'pro112-wake-state: start=(\d+) end=(\d+) acquire=(\d+) release=(\d+) ' +
                     ' '.join(k+r'=(0x[0-9a-f]{16})' for k in
                              ('first_req', 'first_ack', 'on_req', 'on_ack', 'thread', 'final_req', 'final_ack')),
                     rows[1])
    require(m, 'wake state')
    start, end, on, off, req, ack, held, ready, thread, last, clear = (int(x, 0) for x in m.groups())
    require(0 < start < end <= start+15000 and 1 <= on <= 4096 and 1 <= off <= 4096, 'deadline')
    require(req <= 1 and ack <= 1 and (on > 1 or req == ack == 1) and held == ready == 1 and
            thread < 0xffffffff and not thread & 7 and last == clear == 0, 'request or release')
    phases = []
    for p in range(2):
        values = []
        for j, offset in enumerate(OFFSETS):
            m = re.fullmatch(f'pro112-engine: phase={p} index={j} offset={offset:#018x} ' +
                             r'value=(0x[0-9a-f]{16})', rows[2+22*p+j])
            require(m and int(m[1], 0) < 0xffffffff, 'engine sample')
            values.append(int(m[1], 0))
        phases.append(values)
    require(phases[0] == phases[1], 'engine drift')
    rings = {}
    for i, name in enumerate(('RCS', 'VCS', 'VECS', 'BCS')):
        tail, head, address, ctl = values[4*i:4*i+4]
        rings[name] = dict(base=hex(BASES[i]), tail=hex(tail), head=hex(head), start=hex(address),
                           control=hex(ctl), enabled=bool(ctl & 1),
                           equal_offsets=(tail & 0x1ffff8) == (head & 0x1ffffc))
    bcs = dict(zip(('mode', 'active', 'instpm', 'state', 'batch'), map(hex, values[17:]), strict=True))
    bcs.update(idle_bit=bool(values[17] & 512), stop_bit=bool(values[17] & 256))
    return dict(elapsed_us=end-start, acquire_polls=on, release_polls=off, first=[req, ack],
                thread=hex(thread), released=True, rings=rings, arbitration=hex(values[16]),
                blitter=bcs, engine_writes=0, hardware_ownership=False)


def verify(folder):
    profile = pro112_route.verify(folder)
    boot, final = [(folder/name).read_text() for name in ('boot.log', 'exit.log')]
    cmd, = [x.removeprefix('cmdline: ') for x in boot.splitlines() if x.startswith('cmdline: ')]
    require(re.fullmatch(RECIPE, cmd) and final.splitlines().count('retina-trial: boot options='+cmd) == 1,
            'wake recipe')
    return dict(session=profile['session'], wake=observation(boot, final))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    print(json.dumps(verify(parser.parse_args().folder), indent=2))
