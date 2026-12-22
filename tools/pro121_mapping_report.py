"""Compare Pro EFI translation samples without inferring engine state."""
import argparse
import hashlib
from pathlib import Path
import re
import struct

from pro121_efi_report import FILES, verify


def fixture_digest(start, end):
    return hashlib.sha256(b''.join(struct.pack('<Q', 0x90001001 + i * 4096)
                                   for i in range(start, end))).hexdigest()


def replay(session, logs, release, fixture=False, *, first=False, readers=False):
    status = verify(session, logs, release, synthetic=fixture, first=first, readers=readers)
    if status not in ('consistent', 'live') or ((fixture or first or readers) and status != 'consistent'):
        raise ValueError('no comparable kernel survey')

    def rows(name):
        return [line for line in logs[name].decode().splitlines() if line.startswith('pro121-map')]

    evidence = rows('boot.log')
    if len(evidence) != 4 or rows('exit.log') != evidence:
        raise ValueError('incomplete or late evidence')
    boot = logs['boot.log'].decode()
    stamps = re.search(r'^pro121-efi-boot: start=(\d+) exit=(\d+)', boot, re.M)
    if not stamps:
        raise ValueError('missing early timing')
    start, exit_stamp = map(int, stamps.groups())
    hashes = 'registers=([0-9a-f]{64}) ggtt=([0-9a-f]{64})'
    match = re.fullmatch(r'pro121-map: loaded=(\d+) prepared=(\d+) observed=(\d+) ' + hashes, evidence[0])
    if not match:
        raise ValueError('invalid mapping header')
    loaded, prepared, observed = map(int, match.groups()[:3])
    if not start < loaded < prepared < exit_stamp < observed < 2**64:
        raise ValueError('invalid sample order')
    tables = [match.groups()[3:], *re.findall('^pro121-efi-(?:before|after): ' + hashes, boot, re.M)]
    if len(tables) != 3:
        raise ValueError('missing full survey')
    if fixture:
        expected = fixture_digest(0, 4160), fixture_digest(16111, 16127)
    stages = {}
    for stage, line, table in zip(('preload', 'prestart', 'kernel'), evidence[1:], tables):
        match = re.fullmatch(rf'pro121-map: stage={stage} base=([0-9a-f]{{16}}) width=(\d+) '
                             r'height=(\d+) pitch=(\d+) frame=([0-9a-f]{64}) ring=([0-9a-f]{64})', line)
        if not match:
            raise ValueError('invalid stage or order')
        base, w, h, pitch, frame, ring = match.groups()
        if not (0 < int(w) <= 16384 and 0 < int(h) <= 16384 and
                4 * int(w) <= int(pitch) <= 131072 and 0 < int(base, 16) < 2**64-int(h)*int(pitch)):
            raise ValueError('invalid descriptor')
        if fixture and (frame, ring) != expected:
            raise ValueError('wrong synthetic region')
        stages[stage] = dict(display=(base, w, h, pitch), frame=frame, ring=ring,
                             registers=table[0], ggtt=table[1])
    for a, b in (('preload', 'prestart'), ('prestart', 'kernel')):
        left, right = stages[a], stages[b]
        if left['ggtt'] == right['ggtt'] and any(left[k] != right[k] for k in ('frame', 'ring')):
            raise ValueError('region conflicts with table')
        if fixture and any(left[k] != right[k] for k in ('ggtt', 'registers')):
            raise ValueError('unexpected synthetic change')
    return stages


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--fixture', action='store_true')
    group.add_argument('--release')
    args = parser.parse_args()
    session = (args.directory/'first').read_text() if args.fixture else args.directory.name
    logs = {name: (args.directory/name).read_bytes() for name in FILES}
    stages = replay(session, logs, '0000000000000001' if args.fixture else args.release, args.fixture)
    previous = None
    for name, row in stages.items():
        changes = [key for key in row if previous and previous[key] != row[key]]
        print(name, *row['display'], 'changed', changes)
        previous = row
