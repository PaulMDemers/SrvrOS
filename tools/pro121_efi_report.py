"""Check one Pro observation session against an independently selected release."""
import argparse
from pathlib import Path
import re

FILES = ('boot.log', 'session-a.log', 'exit.log')
STATUS = ('system', 'exit', 'table', 'record', 'range', 'copy', 'binding',
          'live', 'changed', 'missing', 'consistent')


def verify(session, snapshots, release, *, synthetic=False, park=False, residency=False, peer=False, wake=False, vtd=False):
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
    option = 'srvros.pro121-park=once ' if park else ''
    if vtd:
        if park or wake or peer or residency:
            raise ValueError('incompatible VT-d profile')
        option = 'srvros.pro121-vtd=compare '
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
    # Only the relay v7 and later uses four extra single-word UC windows.
    wake = any(line.startswith('pro121-wake-pair:') for line in lines)
    if wake or any(line.startswith(('pro121-providers: version=7 ', 'pro121-providers: version=8 ', 'pro121-providers: version=9 ', 'pro121-providers: version=10 ', 'pro121-media:', 'pro121-opens:', 'pro121-split:', 'pro121-platform:')) for line in lines):
        import pro121_efi_agents
        if not matched or 'wake_pair' not in pro121_efi_agents.decode(previous.decode(), synthetic)['routes']:
            raise ValueError('unverified wake observation')
    limit = 0 if synthetic else (4127 if wake else 4123)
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
    if vtd:
        if matched and not wake:
            raise ValueError("missing paired wake survey")
        check_vtd(snapshots['boot.log'].decode().splitlines(), lines, matched, synthetic, start, exit_time)
    if park:
        check_park(snapshots['boot.log'].decode().splitlines(), lines, matched, synthetic)
    return STATUS[status]


def check_vtd(first, lines, matched, synthetic, start, exit_time):
    rows = [line for line in lines if line.startswith('pro121-vtd')]
    if rows != [line for line in first if line.startswith('pro121-vtd')]:
        raise ValueError('late VT-d observation')
    if not matched and rows == ['pro121-vtd: no verified EFI observation, grants=0']:
        return
    if not matched or len(rows) != 2 or rows[0] != (
            f'pro121-vtd: v=1 synthetic={int(synthetic)} efi=0x00000000c3000000 '
            'kernel=0x0000000041000000 stable=1 pointers_equal=1 expected=1 grants=0'):
        raise ValueError('inconsistent VT-d observation')
    times = re.fullmatch(r'pro121-vtd-time: start=(\d+) measured=(\d+) exit=(\d+) sampled=(\d+)', rows[1])
    if not times:
        raise ValueError('missing VT-d times')
    a, b, c, d = map(int, times.groups())
    if not (a == start and c == exit_time and 0 < a < b < c < d < 2**64 and d-a <= 2**38):
        raise ValueError('wrong boot or observation order')
    if not synthetic:
        required = [f'bcm43602-dma: sample={i} gsts=0x0000000041000000 translation=0 root_present=1'
                    for i in range(2)]
        required += ['bcm43602-dma: unmapped=1',
                     'bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0']
        if [s for s in first if s.startswith(('bcm43602-dma: sample=', 'bcm43602-dma: unmapped=',
                                              'bcm43602-dma: observed='))] != required:
            raise ValueError('VT-d inventory mismatch')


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
    parser.add_argument('--vtd', action='store_true')
    args = parser.parse_args()
    try:
        result = verify(args.session.name, {n: (args.session/n).read_bytes() for n in FILES}, args.release, vtd=args.vtd)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(f'{args.session.name} release={args.release} status={result} grants=0')
    if result != 'consistent':
        raise SystemExit(1)
