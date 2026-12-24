"""Replay a plausible boot transcript through the real boot and workspace logs."""
from pathlib import Path
import subprocess
import sys

from pro121_damage_trial import EARLY, verify_early
from test_pro121_damage import rows


def check(binary):
    # Approximate non-damage output before desktop startup from the previous
    # native session. The old and new reservations receive identical bytes.
    prefix = b'srvros: entering kernel\n'+EARLY+b'\ncmdline: fixture\n'
    body = rows(2750000, 40000)
    assert len(body) == 1273
    for i in range(1, len(body)):
        fields = body[i].split(',')
        fields[-3:] = ['120', '18000', '38000']
        body[i] = ','.join(fields)
    initial = prefix.ljust(13156, b'.')+b'\n'+('\n'.join(body)+'\n').encode()+b'.'*12234
    assert 65536 < len(initial) < 131072
    for data in (initial, initial.ljust(131072, b'.')):
        for mode in ('late', 'early'):
            subprocess.run([str(binary.resolve()), mode], input=data, check=True)
    verify_early(initial)
    for broken in (initial.replace(EARLY, b''), initial.replace(EARLY, EARLY+b'\n'+EARLY),
                   initial.replace(EARLY, b'')+b'\n'+EARLY, initial+b'\nworkspace-log: REFUSED'):
        try:
            verify_early(broken)
        except ValueError:
            continue
        raise AssertionError('invalid boot prefix accepted')


def check_shapes(binary):
    from pro121_shapes_trial import EARLY as marker, verify_early as verify_shapes
    from test_pro121_shapes import rows as shape_rows
    prefix = b'srvros: entering kernel\n'+marker+b'\ncmdline: fixture\n'
    body = shape_rows(2750000, 41000)
    assert len(body) == 2235
    for i in range(1, len(body)):
        fields = body[i].split(',')
        fields[-3:] = ['120', '18000', '38000']
        body[i] = ','.join(fields)
    initial = prefix.ljust(13156, b'.')+b'\n'+('\n'.join(body)+'\n').encode()+b'.'*12234
    assert 131072 < len(initial) < 262144
    for data in (initial, initial.ljust(262144, b'.')):
        for mode in ('late-shapes', 'shapes'):
            subprocess.run([str(binary.resolve()), mode], input=data, check=True)
    capture = initial+b'\nworkspace-log: snapshot=boot.log tail_limit=262144\n'
    verify_shapes(capture)
    for bad in (capture.replace(marker, EARLY), capture.replace(b'tail_limit=262144', b'tail_limit=131072'),
                capture.ljust(262145, b'.')):
        try:
            verify_shapes(bad)
        except ValueError:
            continue
        raise AssertionError('invalid shapes capture accepted')


if __name__ == '__main__':
    check_shapes(Path(sys.argv[1]))
    check(Path(sys.argv[1]))
