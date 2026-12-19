"""Check one Pro observation session against an independently selected release."""
import argparse
from pathlib import Path
import re

FILES = ('boot.log', 'session-a.log', 'exit.log')
STATUS = ('system', 'exit', 'table', 'record', 'range', 'copy', 'binding',
          'live', 'changed', 'missing', 'consistent')


def verify(session, snapshots, release, *, synthetic=False):
    if not re.fullmatch('session-[0-9a-f]{16}-[0-9a-f]{2}', session):
        raise ValueError('invalid session name')
    if not re.fullmatch('[0-9a-f]{16}', release) or not int(release, 16):
        raise ValueError('invalid release')
    previous = b''
    for i, name in enumerate(FILES):
        data = snapshots[name]
        if not data.startswith(previous) or re.findall(
                rb'^workspace-log: snapshot=(\S+)', data, re.M) != [n.encode() for n in FILES[:i+1]]:
            raise ValueError(f'inconsistent snapshot {name}')
        offset = data.rfind(b'workspace-log: snapshot=')
        if not re.fullmatch(rb'workspace-log: snapshot=\S+ monotonic_us=\d+ total_before='
                            + str(offset).encode() + rb' tail_limit=\d+\n', data[offset:]):
            raise ValueError(f'incomplete snapshot {name}')
        previous = data
    lines = previous.decode().splitlines()

    def one(prefix, pattern):
        found = [line for line in lines if line.startswith(prefix)]
        match = len(found) == 1 and re.fullmatch(pattern, found[0][len(prefix):])
        if not match:
            raise ValueError(f'invalid or missing {prefix}')
        return match.groups()

    mode = 'synthetic' if synthetic else 'observe'
    one('cmdline: ', re.escape(f'srvros.storage=ram srvros.pro121-efi={mode} '
        f'srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release={release}'))
    one('workspace-log: directory=', f'/work/srvros-work/Logs/{session} periodic_seconds=10')
    one('pro121-efi-return: ', 'checkpoint=1 guards=1 workspace=8adf57e0')
    status, matched, surveyed, maps, closed = map(int, one('pro121-efi: ',
        rf'v=2 release={release} synthetic={int(synthetic)} status=(\d+) matched=([01]) '
        r'surveyed=([01]) maps=(\d+) unmaps=(\d+) uncertain=0 grants=0'))
    start, exit_time = map(int, one('pro121-efi-boot: ', r'start=(\d+) exit=(\d+) cpu=\d+ smi=\d+'))
    limit = 0 if synthetic else 4123
    if (status >= len(STATUS) or matched != (status == 10) or maps != closed or maps > limit
            or (surveyed and (maps != limit or not start)) or (matched and not surveyed)
            or (start and start >= exit_time) or (not start and exit_time)):
        raise ValueError('inconsistent observation')
    hashes = 'registers=([0-9a-f]{64}) ggtt=([0-9a-f]{64})'
    if start:
        before = one('pro121-efi-before: ', hashes)
    if surveyed:
        after = one('pro121-efi-after: ', hashes + ' aliases=1032194')
        if matched and before != after:
            raise ValueError('inconsistent fingerprints')
    if sum(line.startswith('pro121-efi') for line in lines) != 3 + bool(start) + surveyed:
        raise ValueError('unexpected observation records')
    return STATUS[status]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    parser.add_argument('release')
    args = parser.parse_args()
    try:
        result = verify(args.session.name, {n: (args.session/n).read_bytes() for n in FILES}, args.release)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(f'{args.session.name} release={args.release} status={result} grants=0')
    if result != 'consistent':
        raise SystemExit(1)
