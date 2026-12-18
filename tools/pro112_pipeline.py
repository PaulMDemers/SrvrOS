"""Join Retina drag samples to the exact broker submissions and hardware intervals.

Fields are microseconds except seq, tiles, kib and refresh counts. The first
upload follows all composition callbacks. copy_flush includes the interleaved
tile copy, clflush and final fence. Service boundaries also validate the lease.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
from statistics import median

import pro112_broker
import pro112_wake

DIGITS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_'
KERNEL = 'high low tiles pack service1 copy_flush service2 coverage wait finish'.split()
CLIENT = 'seq input compose upload present kib'.split()


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def decode(text, tag, names, count, batch):
    rows = []
    for line in text.splitlines():
        if not line.startswith(tag):
            continue
        match = re.fullmatch(tag + r' (\d+) ([A-Za-z0-9_-]+)', line)
        check(match and int(match[1]) == len(rows)+1, 'Missing or unordered '+tag)
        data = match[2]
        step = 3*len(names)
        check(len(data) == step*min(batch, count-len(rows)), 'Truncated '+tag)
        for i in range(0, len(data), step):
            values = [DIGITS.index(data[j])*4096 + DIGITS.index(data[j+1])*64 + DIGITS.index(data[j+2])
                      for j in range(i, i+step, 3)]
            check(max(values) < 262143, 'Overflow '+tag)
            rows.append(dict(zip(names, values)))
    check(len(rows) == count, 'Wrong record count '+tag)
    return rows


def join(text, proof, motion=None):
    frames = proof['frames']
    kernel = decode(text, 'pipe112-k:', KERNEL, frames, 6)
    client = decode(text, 'pipe112-u:', CLIENT, proof['moves'], 10)
    check(sum(k['tiles'] for k in kernel) == proof['tiles'], 'Tile accounting')
    check((motion is None) == proof['vm'], 'Wrong environment')
    if motion:
        check(motion['frames'] == frames and len(motion['intervals']) == frames+1, 'Plane count')
    for i, k in enumerate(kernel):
        check(k['low'] < 65536 and k['tiles'] <= 5175 and (i >= 2 or k['tiles'] == 5175), 'Invalid broker fields')
        k['gap'] = k.pop('high')*65536 + k.pop('low')
        check(k['gap'] <= proof['elapsed_us'] and (i or not k['gap']), 'Bad broker gap')
        check((k['wait'] > 0) if motion else not any(k[key] for key in KERNEL[4:]), 'Unexpected scanout')
    if 'reuse112-' in text:
        user = [line for line in text.splitlines() if line.startswith('reuse112-user:')]
        m = re.fullmatch(r'reuse112-user: moves=(\d+) reused=(\d+)', user[0]) if len(user)==1 else None
        check(m and int(m[1])==len(client) and 0<int(m[2])<=len(client), 'Window reuse accounting')
        counts = decode(text, 'reuse112-k:', ['candidates','high','low'], frames, 20)
        for i,(k,c) in enumerate(zip(kernel,counts)):
            lines = c['high']*65536+c['low']
            check(k['tiles']<=c['candidates']<=5175 and c['low']<65536 and
                  k['tiles']<=lines<=64*k['tiles'] and (i>=2 or lines==5175*64),
                  'Invalid tile delta')
            k.update(candidates=c['candidates'], lines=lines)
    if 'gap112-' in text:
        # Scheduler state and loop phases overlap. Do not add them.
        names = 'seq between blocked ready gui_wait clients loops dispatches'.split()
        gaps = decode(text, 'gap112-u:', names, len(client), 7)
        for u, g in zip(client, gaps):
            check(g.pop('seq') == u['seq'] and g['loops'], 'Wrong gap sequence')
            for key in names[1:6]:
                g[key] *= 8
            check(1 <= u['seq'] <= frames, 'Invalid gap frame')
            check(max(g['blocked'] + g['ready'], g['gui_wait'] + g['clients']) <= g['between']
                  <= kernel[u['seq']-1]['gap'],
                  'Invalid interframe timing')
            u.update(g)
    last = 0
    moves = []
    for u in client:
        seq = u['seq']
        check(last < seq <= frames and u['kib'] > 0, 'Invalid drag sequence')
        last = seq
        k = kernel[seq-1]
        subtotal = sum(k[key] for key in KERNEL[3:])
        check(u['present'] >= subtotal, 'Inconsistent syscall timing')
        row = dict(u, **k, syscall_other=u['present']-subtotal, audit=seq<=2 or seq%30==0)
        if motion and seq>1:
            # Previous latch acceptance to current arm, including idle/input time.
            span = kernel[seq-2]['finish'] + k['gap'] + subtotal - k['wait'] - k['finish']
            other = span - sum(row[name] for name in ('input','compose','upload',*KERNEL[3:8]))
            check(other >= 0, 'Overlapping client and kernel timestamps')
            row.update(to_arm=span, other_before_arm=other,
                       refreshes=motion['intervals'][seq-1], latch=motion['latch_frames'][seq-1])
        moves.append(row)
    return moves


def summary(rows):
    keys = ('input','compose','upload','pack','service1','copy_flush','service2','coverage',
            'other_before_arm','to_arm','wait','finish','syscall_other','present','tiles','kib')
    if rows and 'lines' in rows[0]:
        keys += ('candidates','lines')
    if rows and 'between' in rows[0]:
        keys += ('between','blocked','ready','gui_wait','clients','loops','dispatches')
    return dict(count=len(rows), refreshes=dict(Counter(r['refreshes'] for r in rows)),
                median={k:median(r[k] for r in rows) for k in keys} if rows else {})


def native(folder, held_exit):
    verified = pro112_wake.verify(folder, held_exit=held_exit)
    proof = verified['broker']
    motion = verified['wake']['motion']
    moves = trace = None
    for name in ('boot','window','ecam','exit'):
        text = (folder/(name+'.log')).read_text()
        lines = [s for s in text.splitlines() if s.startswith(('pipe112-k:', 'pipe112-u:', 'reuse112-', 'gap112-'))]
        if trace is None:
            trace = lines
            moves = join(text, proof, motion)
        check(lines == trace, 'Pipeline traces differ')
    # Exclude first motion after a pause from steady-motion statistics.
    steady = [cur for prev,cur in zip(moves, moves[1:]) if cur['seq']==prev['seq']+1]
    check(steady, 'No consecutive drag samples')
    groups = {'steady':steady, 'audit':[r for r in steady if r['audit']]}
    for n in sorted({r['refreshes'] for r in steady}):
        groups[f'refreshes_{n}'] = [r for r in steady if r['refreshes']==n]
    return dict(session=verified['session'], summary={k:summary(v) for k,v in groups.items()}, moves=moves)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--held-exit', action='store_true')
    mode.add_argument('--vm', action='store_true')
    args = parser.parse_args()
    if args.vm:
        text = args.source.read_text(errors='replace')
        result = join(text, pro112_broker.verify(text, vm=True, apps=True))
    else:
        result = native(args.source, args.held_exit)
    print(json.dumps(result, indent=2))
