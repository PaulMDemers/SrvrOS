"""Check one Pro observation session against an independently selected release."""
import argparse
from pathlib import Path
import re

FILES = ('boot.log', 'session-a.log', 'exit.log')
STATUS = ('system', 'exit', 'table', 'record', 'range', 'copy', 'binding',
          'live', 'changed', 'missing', 'consistent')


def verify_snapshots(session, snapshots, release):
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
    return previous


def verify(session, snapshots, release, *, synthetic=False, park=False, residency=False, peer=False, wake=False, first=False, readers=False):
    previous = verify_snapshots(session, snapshots, release)
    lines = previous.decode().splitlines()

    def one(prefix, pattern):
        found = [line for line in lines if line.startswith(prefix)]
        match = len(found) == 1 and re.fullmatch(pattern, found[0][len(prefix):])
        if not match:
            raise ValueError(f'invalid or missing {prefix}')
        return match.groups()

    mode = 'synthetic' if synthetic else 'observe'
    option = 'srvros.pro121-park=once ' if park else ''
    if readers:
        if synthetic or park or residency or peer or wake or first:
            raise ValueError('invalid reader profile')
        if readers is not True and readers not in ('irq', 'psr-dry', 'routing'):
            raise ValueError('unknown reader profile')
        profile = 'pair' if readers is True else readers
        option = f'srvros.pro121-readers={profile} '
    if first:
        if synthetic or park or residency or peer or wake:
            raise ValueError('invalid first BCS profile')
        if first is not True and first not in ('init', 'stream', 'compare', 'linear'):
            raise ValueError('invalid BCS survey')
        profile = 'first' if first is True else first
        option = f'srvros.pro121-bcs={profile} '
    if wake:
        if not park or peer or residency:
            raise ValueError('invalid wake profile')
        profile = 'once' if wake is True else wake
        if profile not in ('once', 'cycles32', 'pair32', 'rtc', 'all4'):
            raise ValueError('unknown wake recipe')
        option += f'srvros.pro121-cpu-wake={profile} '
    if peer:
        if not park or residency:
            raise ValueError('invalid peer profile')
        option += 'srvros.pro121-peer=c3 '
    if residency:
        if not park:
            raise ValueError('parked ownership required')
        option += 'srvros.pro121-residency=read-only '
    one('cmdline: ', re.escape(f'srvros.storage=ram srvros.pro121-efi={mode} {option}'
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
    if park:
        check_park(snapshots['boot.log'].decode().splitlines(), lines, matched, synthetic)
    return STATUS[status]


def check_park(first, lines, matched, synthetic):
    def records(rows):
        return [s for s in rows if s.startswith(('pro121-ap:', 'pro121-cpu:'))]
    evidence = records(first)
    if evidence != records(lines):
        raise ValueError('late processor evidence')
    if not matched:
        if evidence != ['pro121-cpu: refused=1 correlated=0 published=0']:
            raise ValueError('unexpected publication')
        return
    if len(evidence) != 4:
        raise ValueError('processor evidence incomplete')
    summary = re.fullmatch(r'pro121-cpu: v=1 bsp=0 signature=([0-9]+) mask=15 limit_us=20000 pass=1 policy_writes=0',
                           evidence[-1])
    if not summary or not int(summary[1]) or (not synthetic and int(summary[1]) != 0x306d4):
        raise ValueError('processor admission failed')
    for i, row in enumerate(evidence[:3], 1):
        match = re.fullmatch(rf'pro121-ap: slot={i} id={i} signature={summary[1]} rounds=32 state=2 fault=0 '
                             r'ready_us=([0-9]+) worst_us=([0-9]+) stop_us=([0-9]+)', row)
        if not match or max(map(int, match.groups())) > 20000:
            raise ValueError('invalid processor receipt')
    if not synthetic:
        for marker, count in [('bcm43602-pin: installed=1', 1),
                              ('list_running=1 receive_running=1 issued_or_active=0', 2),
                              ('translation=0 root_present=1', 2),
                              ('observed=1 fenced=1 domain_verified=0 live_allowed=0', 1)]:
            if sum(marker in line for line in first) != count:
                raise ValueError('missing or inconsistent DMA guard')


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
