"""Coordinated C3 receipts: protocol success is distinct from observed residency."""
import re
from hardware_ap_owner import ap_owner_result, _parse_owner
from hardware_cpu_load import idle_prerequisites, mwait_result

def _result(text, *, air71=False, peer_only=False):
    heads=[s for s in text.splitlines() if s.startswith('ap-c3:')]
    if len(heads)!=1:return None
    m=re.fullmatch(r'ap-c3: v=1 mode=(native|vm-simulation) epoch=([0-9]+) rounds=32 fault=0 config=([0-9]+) limit_us=20000 completed=yes retained=yes',heads[0])
    if not m:return None
    mode,epoch,config=m.groups();epoch,config=int(epoch),int(config)
    native=mode=='native'
    if not 0<epoch<2**64 or not 0<=config<2**64 or (native and not 2<=config&15<=8) or (not native and config):return None
    owner_lines=[s for s in text.splitlines() if s.startswith('ap-owner-cpu:')]
    owner_header='ap-owner: v=1 admitted=1 mode='+('native' if native else 'vm')+' cpus=4 bsp=0 mask=15 method='+('monitor-c1' if native else 'pause')+' rounds=32 limit_us=20000 retained=yes'
    tails=[s for s in text.splitlines() if s.startswith('ap-owner: completed=')]
    if len(tails)!=1:return None
    original_heads=[s for s in text.splitlines() if s.startswith('ap-owner: v=')]
    if len(original_heads)>1:return None
    if peer_only:
        if epoch != 1 or original_heads != [owner_header] or (native and config != 0x408):
            return None
        owner = _parse_owner(text, 0x306d4)
    elif air71:
        if not native or config != 0x408 or original_heads != [owner_header]:
            return None
        owner = _parse_owner(text, 0x306d4)
    else:
        owner=ap_owner_result('\n'.join([*(original_heads or [owner_header]),*owner_lines,*tails]))
    if not owner or owner['mode']!=('native' if native else 'vm') or owner['cpus']!=4:return None
    peer_lines=[s for s in text.splitlines() if s.startswith('ap-c3-peer:')];peers={}
    for line in peer_lines:
        m=re.fullmatch(r'ap-c3-peer: id=([123]) mode=([12]) armed=32 done=32 attempts=32 early=0 config=([0-9]+),([0-9]+)',line)
        if not m:return None
        cpu,pm,a,b=map(int,m.groups())
        if cpu in peers or pm!=(1 if native else 2) or a!=config or b!=config:return None
        peers[cpu]=True
    if len(peer_lines)!=3 or set(peers)!={1,2,3}:return None
    lines=[s for s in text.splitlines() if s.startswith('ap-c3-round:')];rows=[];order=None
    for seq,line in enumerate(lines,1):
        m=re.fullmatch(r'ap-c3-round: seq=([0-9]+) us=([0-9]+) tsc=([0-9]+) core=([0-9]+) package=([0-9]+) p0=([0-9]+),([0-9]+),([0-9]+) p1=([0-9]+),([0-9]+),([0-9]+) p2=([0-9]+),([0-9]+),([0-9]+)',line)
        if not m:return None
        v=list(map(int,m.groups()))
        if any(x>=2**64 for x in v):return None
        n,us,tsc,core,pkg=v[:5];p=[v[5:8],v[8:11],v[11:14]];ids=[x[0] for x in p]
        if n!=seq or not 0<=us<=20000 or core>tsc or pkg>tsc or set(ids)!={1,2,3} or (order is not None and ids!=order):return None
        if any(c>t or (native and not t) for _,t,c in p) or (native and not tsc):return None
        if not native and (tsc or core or pkg or any(t or c for _,t,c in p)):return None
        order=ids;rows.append(dict(seq=seq,us=us,tsc=tsc,core=core,package=pkg,peers=p))
    if len(rows)!=32:return None
    sums={k:sum(r[k] for r in rows) for k in ('tsc','core','package')}
    if any(x>=2**64 for x in sums.values()):return None
    if native and not peer_only:
        mw=mwait_result(text)
        if not mw or mw['status']!='PASS' or mw['hint']!=16 or mw['epoch']!=epoch:return None
        d=mw['residency']
        if (d['tsc'],d['core_c3'],d['package_c3'])!=(sums['tsc'],sums['core'],sums['package']):return None
        audit=[s for s in text.splitlines() if s.startswith('cpu-idle-audit:')]
        if len(audit)!=1 or f'e2_start={config} e2_end={config}' not in audit[0]:return None
    return dict(status='PASS',mode=mode,epoch=epoch,rounds=32,max_round_us=max(x['us'] for x in rows),
                bsp_totals=sums,bsp_core_c3_observed=bool(native and sums['core']),
                package_c3_observed=bool(native and sums['package']),
                peer_core_c3_observed={str(i):bool(native and any(c for row in rows for cpu,t,c in row['peers'] if cpu==i)) for i in (1,2,3)},
                ownership=dict(owner, c3_requested=True),rows=rows,scope='bounded coordination; residency zero is valid but unobserved; no energy or SMP scheduling acceptance')

def air72_peer_result(text, *, vm=False):
    """Validate the active-BSP diagnostic. APIC 2 represents core 1."""
    lines = text.splitlines()
    if (any(line.startswith(("cpu-mwait:", "cpu-mwait-deep:", "ap-package:", "ap-platform:"))
            for line in lines) or
            [line for line in lines if line.startswith("air72-peer:")] !=
            ["air72-peer: mailboxes=ready bsp=active hint=16 rounds=32 hold_us=3000"] or
            [line for line in lines if line.startswith("laptop-capture: completed=")] !=
            ["laptop-capture: completed=yes"]):
        return None
    try:
        result = _result(text, peer_only=True)
    except (ValueError, KeyError, OverflowError):
        return None
    if not result or result["mode"] != ("vm-simulation" if vm else "native"):
        return None
    if any(row["us"] < 3000 for row in result["rows"]):
        return None
    # Siblings share this counter. Never sum their observations.
    samples = [(t,c) for row in result["rows"] for cpu,t,c in row["peers"] if cpu == 2]
    elapsed = sum(t for t,c in samples)
    residency = sum(c for t,c in samples)
    if elapsed >= 2**64 or residency > elapsed:
        return None
    result["secondary_core_c3_bp"] = None if vm else 10000 * residency // elapsed
    result["scope"] = "secondary processor waits with active BSP"
    return result


def ap_c3_result(text):
    try:return _result(text)
    except (ValueError,KeyError,OverflowError):return None

def air71_c3_result(text, *, package=False):
    """One representative per physical core. Each uses its own TSC bracket."""
    try:
        lines = text.splitlines()
        if any(line.startswith("ap-platform") for line in lines):
            return None
        if any(line.startswith("ap-package") for line in lines) != package:
            return None
        if [line for line in lines if line.startswith("laptop-capture: completed=")] != ["laptop-capture: completed=yes"]:
            return None
        result = _result(text, air71=True)
        if not result:
            return None
        prereq = idle_prerequisites(text)
        if prereq["raw_leaf_b"] != [[1, 2, 256, 0], [4, 4, 513, 0], [0, 0, 2, 0]]:
            return None
        # IDs 0/1 and 2/3 share counters. Never add sibling deltas.
        bsp = result["bsp_totals"]
        second = [(t, c) for row in result["rows"] for cpu, t, c in row["peers"] if cpu == 2]
        ticks = sum(t for t, _ in second)
        if not 0 < ticks < 2**64:
            return None

        def measurement(tsc, c3):
            return dict(tsc=tsc, c3=c3, observed=bool(c3), basis_points=c3 * 10000 // tsc)

        result["core_by_apic"] = {"0": measurement(bsp["tsc"], bsp["core"]),
                                  "2": measurement(ticks, sum(c for _, c in second))}
        result["package"] = measurement(bsp["tsc"], bsp["package"])
        return result
    except (ValueError, KeyError, OverflowError):
        return None


def air71_last_attempt(text):
    """Diagnostic evidence only. Never substitute this for a completed round."""
    def rows(prefix, pattern, count):
        lines = [line for line in text.splitlines() if line.startswith(prefix)]
        if len(lines) != count:
            raise ValueError
        for line in lines:
            match = re.fullmatch(prefix + " " + pattern, line)
            if not match:
                raise ValueError
            values = tuple(map(int, match.groups()))
            if max(values) >= 2**64:
                raise ValueError
            yield values

    def measure(begin, end, ticks):
        if not 0 < begin < end or ticks > end - begin:
            raise ValueError
        return dict(tsc=end-begin, c3=ticks, basis_points=ticks*10000//(end-begin))

    try:
        owner = _parse_owner(text, 0x306d4)
        if not owner or owner['mode'] != 'native':
            return None
        (rounds, fault), = rows('ap-c3:', r'v=1 mode=native epoch=[1-9]\d* rounds=(\d+) fault=(\d+) config=1032 limit_us=20000 completed=(?:yes|NO) retained=yes', 1)
        (seq, finish, begin, release, released, end, core, package), = rows(
            'air71-c3-last:', r'v=1 seq=(\d+) finish=([01]) begin=(\d+) release=(\d+) released=(\d+) end=(\d+) core=(\d+) package=(\d+)', 1)
        if not (1 <= seq <= 32 and begin < release <= released <= end):
            return None
        if (fault and seq != rounds+1) or (not fault and (rounds != 32 or seq != 32 or not finish)):
            return None
        peers = {}
        for cpu, armed, done, attempts, early, before, after in rows(
                'ap-c3-peer:', r'id=([123]) mode=1 armed=(\d+) done=(\d+) attempts=(\d+) early=(\d+) config=(\d+),(\d+)', 3):
            if cpu in peers or not done <= attempts <= armed <= seq or early not in (0, seq):
                return None
            if done == seq and (before != 1032 or after != 1032):
                return None
            peers[cpu] = (done, early)
        wake = {}
        for n, cpu, valid, start, stop, delta, command in rows(
                'air71-c3-wake:', r'seq=(\d+) id=([123]) done=([01]) begin=(\d+) end=(\d+) core=(\d+) command=(\d+)', 3):
            done, early = peers[cpu]
            if n != seq or cpu in wake or valid != (done == seq):
                return None
            if not valid:
                if start or stop or delta or command or early or not fault:
                    return None
                wake[cpu] = None
                continue
            commands = {256+seq:'armed', 512+seq:'resume', 2**64-1:'stop'}
            if command not in commands or (early and (not fault or command != 256+seq)):
                return None
            if (command == 512+seq and not finish) or (command == 2**64-1 and not fault):
                return None
            wake[cpu] = dict(measure(start, stop, delta), early=bool(early),
                             command=commands[command], begin=start, end=stop,
                             end_minus_release_tsc=stop-release)
        # The second physical core has two possible observers. Use a single
        # complete bracket, preferring ID 2. Never combine different windows.
        other = next((i for i in (2, 3) if wake[i]), None)
        cores = {"0":measure(begin, end, core)}
        if other:
            cores[str(other)] = wake[other]
        return dict(seq=seq, accepted_rounds=rounds, fault=fault, finish=bool(finish),
                    begin=begin, release=release, released=released, end=end,
                    core_by_apic=cores, package=measure(begin, end, package),
                    peers={str(k):v for k,v in wake.items()},
                    scope="Last attempt only. BSP spans dispatch through release. Peer clocks may differ.")
    except (KeyError, ValueError, OverflowError):
        return None
