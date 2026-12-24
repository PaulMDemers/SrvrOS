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


if __name__ == '__main__':
    check(Path(sys.argv[1]))
