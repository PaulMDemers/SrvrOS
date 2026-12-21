"""Replay the dedicated Pro same-boot mapping and point-zero receipt."""
import argparse
import json
from pathlib import Path
import re

from pro121_mapping_report import FILES, replay as mappings


def sample(text):
    rows = [line for line in text.splitlines() if line.startswith(
        ('pro121-first:', 'pro121-bcs:', 'pro121-wake:', 'pro121-queue:', 'pro121-controls:'))]
    if len(rows) not in (7, 8):
        raise ValueError('expected one guarded point and no further engine observations')

    def read(index, pattern):
        match = re.fullmatch(pattern, rows[index])
        if not match:
            raise ValueError(f'invalid point-zero record {index}')
        return tuple(map(int, match.groups()))

    start, imported = read(0, r'pro121-first: start=(\d+) imported=(\d+)')
    read(1, 'pro121-wake: phase=8 maps=16 retired=16 writes=3 reason=0 released=1 mapping_writes=0')
    request, thread, polls, elapsed = read(2, r'pro121-wake: request=(\d+) ack=0 thread=(\d+) polls=(\d+) '
        r'elapsed_us=(\d+) reads=0 observed=0 stable=0 enabled=0 pending=0')
    awake, = read(3, r'pro121-first: awake_us=(\d+) samples=1 protected=1 backing=1 sealed=1 retire=0 grant=0')
    # The ordinary five-point sequence intentionally stays incomplete.
    read(4, 'pro121-bcs: samples=1 complete=0 base=139264 writes=0')
    begin, end, *words = read(5, r'pro121-bcs: point=0 begin_us=(\d+) end_us=(\d+) tail=(\d+) '
        r'head=(\d+) start=(\d+) ctl=(\d+) lo=(\d+) hi=(\d+)')
    finished, = read(-1, r'pro121-first: end=(\d+) same_table=1 bound=1')
    stamps = re.findall(r'^pro121-map: loaded=\d+ prepared=\d+ observed=(\d+) ', text, re.M)
    starts = re.findall(r'^pro121-efi-boot: start=(\d+) ', text, re.M)
    if (len(stamps) != 1 or starts != [str(start)] or
            not 0 < start < int(stamps[0]) < imported < finished < 2**64):
        raise ValueError('unbound EFI or kernel timestamps')
    if (request > 0xffffffff or request & 65535 or thread > 0xffffffff or thread & 7 or
            not 3 <= polls <= 12288 or not 0 < awake <= begin <= end <= elapsed <= 300000 or
            begin > 200000 or begin-awake > 1000 or end-begin > 1000 or max(words) >= 0xffffffff):
        raise ValueError('invalid wake handshake, timestamp or BCS read')
    state = {(0, 0, 0, 0, 1, 0): 'disabled',
             (0, 0, 0x03eef000, 0xf001, 1, 0): 'enabled-empty'}.get(tuple(words), 'other')
    # Seven records predate the kernel disposition. Preserve those captures.
    if len(rows) == 8:
        inherited, = read(6, r'pro121-first: inherited=([012]) first=16111 pages=16 stable=0 writes=0 retire=0 grant=0')
        if inherited != {'disabled': 1, 'enabled-empty': 2, 'other': 0}[state]:
            raise ValueError('kernel disposition disagrees with inherited queue')
    return dict(state=state, words=dict(zip(('tail', 'head', 'start', 'ctl', 'lo', 'hi'), words)),
                awake_us=awake, begin_us=begin, end_us=end, release_us=elapsed)


def replay(session, logs, release):
    stages = mappings(session, logs, release, first=True)
    first = sample(logs['boot.log'].decode())
    if sample(logs['exit.log'].decode()) != first:
        raise ValueError('late first sample')
    return dict(stages=stages, first=first)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--release', required=True)
    args = parser.parse_args()
    logs = {n: (args.directory/n).read_bytes() for n in FILES}
    print(json.dumps(replay(args.directory.name, logs, args.release), indent=2))
