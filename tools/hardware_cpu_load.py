#!/usr/bin/env python3
"""Parse only a complete, distinct CPU-load capture; never treat it as idle."""
import argparse
import json
from pathlib import Path
import re
from hardware_desktop import device_snapshot
from cpu_capture_format import expand_capture, capture_input


@capture_input
def phase_power(text, start, end):
    samples = {}
    # Deferred records retain their sampling timestamp, not their later print
    # time. Never accept a truncated/overflowed bounded capture as coverage.
    captured = [line for line in text.splitlines() if line.startswith('cpu-load-power: power_state=')]
    receipts = re.findall(r'^cpu-load-power: retained=(\d+) overflow=(\d+)$', text, re.M)
    if captured or receipts:
        if len(receipts) != 1 or receipts[0][1] != '0' or not 0 < int(receipts[0][0]) == len(captured) <= 24:
            return None
    required = ('flags','energy_shift','nominal_mhz','sample_us','interval_us',
                'samples','rejected','energy','aperf','mperf','monotonic_us')
    for line in text.splitlines():
        retained = line.startswith('cpu-load-power: power_state=')
        if retained:
            line = line.replace('cpu-load-power:', 'workspace-devices:', 1)
        parsed = device_snapshot(line)
        if retained and (not parsed or parsed[0] != 'power'):
            return None
        if not parsed or parsed[0] != 'power':
            continue
        s = parsed[1]
        if any(k not in s for k in required):
            return None
        at = s['sample_us']
        if at < start or s['monotonic_us'] > end:
            continue
        if (s['power_state'] != 2 or s['flags'] != 3 or s['energy_shift'] != 14 or
            s['rejected'] or not 0 < s['nominal_mhz'] <= 6400 or s['nominal_mhz'] % 100 or
            not 100000 <= s['interval_us'] <= 5000000 or
            not 0 <= s['monotonic_us']-at <= 3000000 or not 0 <= s['energy'] < 2**32 or
            any(not 0 <= s[k] < 2**64 for k in ('aperf','mperf','samples'))):
            return None
        if at in samples and any(samples[at].get(k) != v for k,v in s.items() if k != 'monotonic_us'):
            return None
        samples[at] = s
    ordered = sorted(samples.values(), key=lambda s:s['sample_us'])
    if len(ordered) < 2:
        return None
    first,last = ordered[0],ordered[-1]
    elapsed = last['sample_us']-first['sample_us']
    if elapsed < 10000000:
        return None
    energy = 0
    for a,b in zip(ordered,ordered[1:]):
        dt = b['sample_us']-a['sample_us']
        if (not 0 < dt <= 20000000 or b['nominal_mhz'] != first['nominal_mhz'] or
            b['samples'] <= a['samples'] or b['aperf'] < a['aperf'] or b['mperf'] < a['mperf']):
            return None
        uj = (((b['energy']-a['energy']) & 0xffffffff)*1000000) >> 14
        if uj*1000//dt > 100000:
            return None
        energy += uj
    m = last['mperf']-first['mperf']
    if not m:
        return None
    mhz = (last['aperf']-first['aperf'])*first['nominal_mhz']//m
    if not 0 < mhz <= 6000:
        return None
    return dict(start_us=first['sample_us'],end_us=last['sample_us'],covered_us=elapsed,
                checkpoints=len(ordered),package_uj=energy,average_package_mw=energy*1000//elapsed,
                active_cpu0_mhz=mhz)



IDLE_NAMES = ('core_c3','core_c6','core_c7','package_c2','package_c3',
              'package_c6','package_c7','package_c8','package_c9','package_c10')

@capture_input
def phase_idle(text, start, end):
    """Read-only captured 06_45/06_3D counters, separate scopes and conservative TSC brackets.

    Exact retained receipt/power pairing is required. Zero is a measurement;
    missing, stale, reset, truncated or malformed telemetry is unavailable.
    """
    lines = [line for line in text.splitlines() if line.startswith('cpu-load-idle:')]
    receipts = re.findall(r'^cpu-load-power: retained=(\d+) overflow=(\d+)$', text, re.M)
    power_lines = [line for line in text.splitlines() if line.startswith('cpu-load-power: power_state=')]
    if len(receipts)!=1 or receipts[0][1]!='0' or not 0<len(lines)==len(power_lines)==int(receipts[0][0])<=24:
        return None
    keys = {'supported','valid','rejected','sample_us','interval_us','interval_tsc','tsc_begin','tsc_end'}
    keys.update(f'c{i}_{suffix}' for i in range(10) for suffix in ('raw','bp'))
    samples = []
    for line,power in zip(lines,power_lines):
        fields=line.split()[1:]
        if any(not re.fullmatch(r'[a-z0-9_]+=\d+',f) for f in fields): return None
        row={k:int(v) for k,v in (f.split('=') for f in fields)}
        if set(row)!=keys or len(fields)!=len(keys) or any(v>=2**64 for v in row.values()): return None
        stamps=re.findall(r' sample_us=(\d+)(?: |$)',power)
        if len(stamps)!=1 or row['sample_us']!=int(stamps[0]): return None
        if (row['supported'] not in (127,1023) or row['valid']!=row['supported'] or row['rejected'] or
            not 100000<=row['interval_us']<=5000000 or not row['interval_tsc'] or
            not 0<row['tsc_begin']<=row['tsc_end'] or
            row['tsc_end']-row['tsc_begin']>row['interval_tsc'] or
            any(row[f'c{i}_bp']>10000 for i in range(10)) or
            any(row[f'c{i}_raw']>=2**60 for i in range(7,10)) or
            sum(row[f'c{i}_bp'] for i in range(3))>10000 or
            sum(row[f'c{i}_bp'] for i in range(3,10))>10000): return None
        if any((row[f'c{i}_raw'] or row[f'c{i}_bp']) for i in range(10) if not row['supported']&(1<<i)): return None
        if samples and (row['supported']!=samples[-1]['supported'] or row['sample_us']<=samples[-1]['sample_us'] or row['tsc_begin']<=samples[-1]['tsc_end']): return None
        samples.append(row)
    selected=[s for s in samples if start<=s['sample_us']<=end]
    if len(selected)<2 or selected[-1]['sample_us']-selected[0]['sample_us']<10000000: return None
    for a,b in zip(samples,samples[1:]):
        if b['sample_us']-a['sample_us']>20000000: return None
        dt=b['tsc_end']-a['tsc_begin']
        delta=[b[f'c{i}_raw']-a[f'c{i}_raw'] for i in range(10)]
        if any(n<0 or n>dt for n in delta) or sum(delta[:3])>dt or sum(delta[3:])>dt: return None
    a,b=selected[0],selected[-1];dt=b['tsc_end']-a['tsc_begin']
    return dict(covered_us=b['sample_us']-a['sample_us'],checkpoints=len(selected),
                start_us=a['sample_us'],end_us=b['sample_us'],tsc_ticks=dt,supported=a['supported'],
                basis_points={name:(b[f'c{i}_raw']-a[f'c{i}_raw'])*10000//dt for i,name in enumerate(IDLE_NAMES) if a['supported']&(1<<i)},
                scope='CPU0 physical core and whole package; lower-bound TSC-bracket ratios; no inferred C0/C1')


@capture_input
def phase_idle_entry(text, start, end):
    """HLT attempts/returns are scheduler observations, not residency durations."""
    headers=[s for s in text.splitlines() if s.startswith('cpu-idle-audit:')]
    entries=[s for s in text.splitlines() if s.startswith('cpu-idle-entry:')]
    idle=[s for s in text.splitlines() if s.startswith('cpu-load-idle:')]
    if len(headers)!=1 or len(entries)!=len(idle) or phase_idle(text,start,end) is None: return None
    def fields(line,keys):
        parts=line.split()[1:]
        if any(not re.fullmatch(r'[a-z0-9_]+=[a-z0-9-]+',p) for p in parts): return None
        d=dict(p.split('=') for p in parts)
        if len(d)!=len(parts) or set(d)!=keys: return None
        for k in keys-{'entry'}:
            if not d[k].isdigit() or int(d[k])>=2**64: return None
            d[k]=int(d[k])
        return d
    h=fields(headers[0],set('version entry policy_writes managed_cpus other_cpus_known monitor leaf1_b leaf5_a leaf5_b leaf5_c leaf5_d e2_start e2_end epoch enters returns ready'.split()))
    if not h or h['version']!=1 or h['entry']!='sti-hlt-cli' or h['policy_writes'] or h['managed_cpus']!=1 or h['other_cpus_known'] or h['monitor'] not in (0,1) or not h['epoch']: return None
    if any(h[k]>=2**32 for k in ('leaf1_b','leaf5_a','leaf5_b','leaf5_c','leaf5_d')): return None
    if not h['monitor'] and any(h[k] for k in ('leaf5_a','leaf5_b','leaf5_c','leaf5_d')): return None
    rows=[]
    for line,paired in zip(entries,idle):
        d=fields(line,{'sample_us','epoch','enters','returns','ready'})
        stamps=re.findall(r' sample_us=(\d+)(?: |$)',paired)
        if not d or d['epoch']!=h['epoch'] or len(stamps)!=1 or d['sample_us']!=int(stamps[0]): return None
        if rows and d['sample_us']<=rows[-1]['sample_us']: return None
        rows.append(d)
    for d in rows+[h]:
        if not 0<=d['enters']-d['returns']<=1: return None
    for a,b in zip(rows,rows[1:]+[h]):
        if any(b[k]<a[k] for k in ('enters','returns','ready')): return None
    selected=[d for d in rows if start<=d['sample_us']<=end]
    if len(selected)<2 or selected[-1]['sample_us']-selected[0]['sample_us']<10000000: return None
    a,b=selected[0],selected[-1]
    def config(raw):
        limit=raw&15
        names=('C0/C1','C2','C3','C6','C7','C7s','C8','C9','C10')
        return dict(raw=raw,limit_encoding=limit,limit=names[limit] if limit<len(names) else 'unknown',
                    cfg_lock=(raw>>15)&1,io_mwait_redirection=(raw>>10)&1,
                    c3_demotion=(raw>>25)&1,c1_demotion=(raw>>26)&1,
                    c3_undemotion=(raw>>27)&1,c1_undemotion=(raw>>28)&1)
    return dict(covered_us=b['sample_us']-a['sample_us'],checkpoints=len(selected),epoch=h['epoch'],
                enters=b['enters']-a['enters'],returns=b['returns']-a['returns'],ready_bypasses=b['ready']-a['ready'],
                firmware_start=config(h['e2_start']),firmware_end=config(h['e2_end']),
                firmware_changed=h['e2_start']!=h['e2_end'],monitor=h['monitor'],
                cpuid5=[h[k] for k in ('leaf5_a','leaf5_b','leaf5_c','leaf5_d')],
                cpuid_logical_capacity=(h['leaf1_b']>>16)&255,initial_apic_id=h['leaf1_b']>>24,
                other_cpus_state='unknown',scope='CPU0 HLT attempts/returns; no time-asleep or C-state inference')

@capture_input
def idle_prerequisites(text):
    """CPU0 capability/configuration only; no observation of live remote CPUs.

    Keep unknown topology layouts explicit rather than guessing a CPU count.
    Historical captures without this new record remain readable, but cannot
    satisfy the new native prerequisite trial's receipt requirement.
    """
    # Bind it to the complete audit/capture, not a stray boot/status line.
    phases=re.findall(r'^cpu-load: phase=idle completed=yes elapsed_us=\d+ start_us=(\d+) end_us=(\d+) chunks=0 checksum=\d+$',text,re.M)
    if len(phases)!=1: return None
    audit=phase_idle_entry(text,*map(int,phases[0]))
    return decode_idle_prerequisites(text,audit)


def decode_idle_prerequisites(text,audit):
    """Pair the CPU0 configuration with a validated same-epoch entry audit."""
    lines=[s for s in text.splitlines() if s.startswith('cpu-idle-prereq:')]
    if len(lines)!=1: return None
    parts=lines[0].split()[1:]
    if any(not re.fullmatch(r'[a-z0-9_]+=\d+(?:,\d+)*',p) for p in parts): return None
    row=dict(p.split('=') for p in parts)
    if len(row)!=len(parts) or set(row)!={'v','epoch','max','b0','b1','b2','apic','misc'}: return None
    widths={'v':1,'epoch':1,'max':1,'b0':4,'b1':4,'b2':4,'apic':2,'misc':2}
    for key,value in row.items():
        values=[int(v) for v in value.split(',')]
        bound=2**64 if key in ('epoch','apic','misc') else 2**32
        if len(values)!=widths[key] or any(v>=bound for v in values): return None
        row[key]=values if widths[key]>1 else values[0]
    if row['v']!=1 or not row['epoch']: return None
    if not audit or audit['epoch']!=row['epoch']: return None
    raw=[row[f'b{i}'] for i in range(3)];topology=None
    if row['max']<11:
        if any(v for level in raw for v in level): return None
    else:
        a,b,z=raw
        # Captured Air SMT/core/terminator layout only. Counts describe
        # addressable topology, not enabled CPUs or remote execution state.
        if (a[2]==256 and b[2]==513 and z[:3]==[0,0,2] and
            a[3]==b[3]==z[3] and 0<=a[0]<=b[0]<=31 and
            0<a[1]<=b[1]<=65535 and b[1]%a[1]==0 and
            a[1]<=2**a[0] and b[1]<=2**b[0]):
            topology=dict(x2apic_id=a[3],smt_shift=a[0],package_shift=b[0],
                          logical_per_core=a[1],logical_per_package=b[1],
                          cores_per_package=b[1]//a[1],scope='CPUID addressable topology, not online CPU count')
    def config(apic,misc):
        return dict(apic_raw=apic,misc_raw=misc,bsp=(apic>>8)&1,
                    apic_enabled=(apic>>11)&1,x2apic_enabled=(apic>>10)&1,
                    monitor_fsm=(misc>>18)&1)
    start=config(row['apic'][0],row['misc'][0]);end=config(row['apic'][1],row['misc'][1])
    return dict(epoch=row['epoch'],max_basic_leaf=row['max'],raw_leaf_b=raw,topology=topology,
                config_start=start,config_end=end,configuration_changed=start!=end,
                monitor_advertised=bool(audit['monitor']),
                monitor_line_min=audit['cpuid5'][0],monitor_line_max=audit['cpuid5'][1],
                monitor_fsm_consistent=bool(start['monitor_fsm']==end['monitor_fsm']==audit['monitor']),
                mwait_extensions=bool(audit['cpuid5'][2]&1),
                masked_interrupt_break=bool(audit['cpuid5'][2]&2),
                cpuid5_substate_nibbles=[(audit['cpuid5'][3]>>(4*i))&15 for i in range(8)],
                other_cpus_state='unknown',remote_observation=False,
                scope='CPU0 read-only prerequisites; no AP startup/IPI/MWAIT or power-policy changes')


@capture_input
def mwait_result(text):
    lines=[s for s in text.splitlines() if s.startswith('cpu-mwait:')]
    if len(lines)!=1: return None
    if lines[0] in ('cpu-mwait: v=1 admitted=0 fallback=hlt','cpu-mwait: v=2 admitted=0 fallback=hlt'):
        return dict(status='refused',fallback='hlt')
    parts=lines[0].split()[1:]
    keys=set('v admitted epoch hint ext cap limit_us tries returns max_us fault hlt rechecks tick_begin tick_end'.split())
    if any(not re.fullmatch(r'[a-z_]+=\d+',s) for s in parts): return None
    row={k:int(v) for k,v in (s.split('=') for s in parts)}
    if len(row)!=len(parts) or set(row)!=keys or any(v>=2**64 for v in row.values()): return None
    if ((row['v'],row['hint']) not in ((1,0),(2,16)) or row['admitted']!=1 or row['ext']!=1 or
        row['cap']!=32 or row['limit_us']!=20000 or row['tries']>32 or row['returns']!=row['tries'] or
        row['hlt']>32 or row['fault'] not in ((0,1,2,3) if row['v']==2 else (0,1,2))): return None
    prereq=idle_prerequisites(text)
    if not prereq or prereq['epoch']!=row['epoch'] or prereq['configuration_changed']: return None
    c=prereq['config_start']
    if (not prereq['monitor_fsm_consistent'] or not prereq['monitor_advertised'] or
        not prereq['mwait_extensions'] or not prereq['masked_interrupt_break'] or
        not prereq['cpuid5_substate_nibbles'][1] or prereq['monitor_line_min']!=64 or prereq['monitor_line_max']!=64 or
        c['bsp']!=1 or c['apic_enabled']!=1 or c['x2apic_enabled']!=0): return None
    audit_line=next(s for s in text.splitlines() if s.startswith('cpu-idle-audit:'))
    counts=dict(s.split('=') for s in audit_line.split()[1:])
    if int(counts['enters'])<row['hlt'] or int(counts['returns'])+1<row['hlt']: return None
    deep=None
    deep_lines=[s for s in text.splitlines() if s.startswith('cpu-mwait-deep:')]
    if row['v']==2:
        if len(deep_lines)!=1:return None
        fields=deep_lines[0].split()[1:]
        if any(not re.fullmatch(r'[a-z_0-9]+=\d+',s) for s in fields):return None
        deep={k:int(v) for k,v in (s.split('=') for s in fields)}
        if (len(fields)!=len(deep) or set(deep)!=set('v epoch arat timer tsc core_c3 package_c3'.split()) or
            any(v>=2**64 for v in deep.values()) or deep['v']!=1 or deep['epoch']!=row['epoch'] or
            deep['arat']!=1 or deep['timer'] not in (0,1) or
            deep['core_c3']>deep['tsc'] or deep['package_c3']>deep['tsc'] or
            not prereq['cpuid5_substate_nibbles'][2] or
            int(counts['e2_start'])!=int(counts['e2_end']) or not 2<=int(counts['e2_start'])&15<=8):return None
    elif deep_lines:return None
    # A fallback is a safety outcome, not successful MWAIT acceptance. Require
    # real tick progress during attempts and the mandatory subsequent HLT path.
    passed=(row['tries']==32 and row['hlt']==32 and not row['fault'] and
            0<row['max_us']<=20000 and row['tick_end']>row['tick_begin'] and
            (deep is None or (deep['timer']==1 and deep['tsc']>0)))
    result=dict(status='PASS' if passed else 'FAILED_OR_INCOMPLETE',**row,
                scope='32 bounded CPU0 waits; masked wait duration, not IRQ dispatch latency')
    if deep is not None:
        deep['valid']=passed
        deep['core_c3_observed']=bool(passed and deep['core_c3'])
        deep['package_c3_observed']=bool(passed and deep['package_c3'])
        result['residency']=deep
    return result


def air71_mwait_result(text, cpu):
    """Validate C1 before C3. CPU0 counters cannot identify a remote blocker."""
    lines = [s for s in text.splitlines() if s.startswith("cpu-air71-mwait:")]
    if len(lines) != 1:
        return None
    m = re.fullmatch(r'cpu-air71-mwait: v=1 counts=([0-9]{1,20}(?:,[0-9]{1,20}){10})', lines[0])
    if not m:
        return None
    v = tuple(map(int, m[1].split(',')))
    stage, fault, edges, epoch, tries, returns, hlt, peak, first, last, shallow_fault = v
    if max(v) >= 2**64 or stage > 4 or fault > 5 or max(tries, returns, hlt) > 32:
        return None
    keys = ("stage", "fault", "rtc_edges", "epoch", "c1_tries", "c1_returns", "hlt",
            "c1_max_us", "tick_begin", "tick_end", "c1_fault")
    report = dict(zip(keys,v), passed=False, remote_state="unknown")
    test = cpu.get("mwait") or {}
    if (test.get("status") != "PASS" or test.get("v") != 2 or not cpu.get("pair") or
            not cpu["pair"]["passed"] or not cpu.get("wake") or
            not (stage == 4 and not fault and not shallow_fault and 2 <= edges <= 11 and
                 epoch == test["epoch"] and tries == returns == hlt == 32 and
                 0 < peak <= 20000 and 0 < first < last < test["tick_begin"])):
        return report
    deep = test["residency"]
    report.update(passed=True, core_c3_bp=deep["core_c3"]*10000//deep["tsc"],
                  package_c3_bp=deep["package_c3"]*10000//deep["tsc"])
    return report


def load_result(text):
    try:text=expand_capture(text)
    except ValueError:text+="\ncpu-load: completed=NO reason=malformed-capture-format\n"
    failure = re.findall(r'^cpu-load: completed=NO reason=(\S+)$',text,re.M)
    rows = re.findall(r'^cpu-load: phase=(idle|load|recovery) completed=yes elapsed_us=(\d+) start_us=(\d+) end_us=(\d+) chunks=(\d+) checksum=(\d+)$',text,re.M)
    valid = (not failure and text.count('cpu-load: completed=yes\n') == 1 and
             'cpu-load-capture: returned=yes process_ok=yes' in text and [r[0] for r in rows] == ['idle','load','recovery'])
    phases = []
    last = None
    for name,elapsed,start,end,chunks,_ in rows:
        elapsed,start,end,chunks = map(int,(elapsed,start,end,chunks))
        if not (0 <= start < end < 2**63 and end-start == elapsed and 30000000 <= elapsed <= 35000000):
            valid = False
        if last is not None and start != last:
            valid = False
        if (name == 'load' and not chunks) or (name != 'load' and chunks):
            valid = False
        last = end
        phases.append(dict(name=name,start_us=start,end_us=end,elapsed_us=elapsed,chunks=chunks,
                           power=phase_power(text,start,end),idle_residency=phase_idle(text,start,end),idle_entry=phase_idle_entry(text,start,end)))
    return dict(completed=bool(valid),failure_reasons=failure,phases=phases if valid else [],
                idle_prerequisites=idle_prerequisites(text) if valid else None,mwait=mwait_result(text),
                scope='single-worker console workload; package power over covered subintervals, not whole-machine power')

def air71_baseline_complete(result):
    """Require covered package power and the seven Broadwell counters in every phase."""
    return (result["completed"] and len(result["phases"]) == 3 and
            all(p["power"] and p["idle_residency"] and p["idle_residency"]["supported"] == 127
                for p in result["phases"]))


@capture_input
def air71_wake_result(text, cpu):
    """Match cumulative IRQ counters to the same retained HLT checkpoints."""
    if not cpu["baseline_complete"] or not all(p["idle_entry"] for p in cpu["phases"]):
        return None
    inventory = [s for s in text.splitlines() if s.startswith("cpu-inventory:")]
    if inventory != ["cpu-inventory: v=1 valid=1 enabled_mask=15 disabled_slots=4 managed=1 mp_request=0 other_states=unknown"]:
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-wake:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(entries) <= 24:
        return None
    samples = []
    previous = [0]*17
    for i, (row, entry) in enumerate(zip(rows, entries)):
        match = re.fullmatch(r'cpu-wake: i=([0-9]{1,2}) lines=([0-9]{1,20}(?:,[0-9]{1,20}){16})', row)
        if not match or int(match[1]) != i:
            return None
        values = list(map(int, match[2].split(',')))
        if any(v < old or v >= 2**64 for v, old in zip(values, previous)):
            return None
        # An IRQ may preempt idle before its return counter increments.
        d = dict(item.split('=') for item in entry.split()[1:])
        if not int(d["returns"]) <= sum(values) <= int(d["enters"]):
            return None
        samples.append((int(d["sample_us"]), values))
        previous = values
    phases = {}
    for phase in cpu["phases"]:
        audit = phase["idle_entry"]
        if not audit or audit["firmware_changed"] or audit["initial_apic_id"] != 0:
            return None
        selected = [(t,v) for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) != audit["checkpoints"] or len(selected) < 2:
            return None
        start, first = selected[0]
        end, last = selected[-1]
        delta = [b-a for a,b in zip(first,last)]
        phases[phase["name"]] = dict(covered_us=end-start, irq0_timer=delta[0],
                                     other_irq_lines=delta[1:16], spurious=delta[16],
                                     total=sum(delta))
    return dict(enabled_apic_ids=[0,1,2,3], managed_cpu=0, other_states="unknown", phases=phases)


@capture_input
def air71_tick_result(text, cpu):
    """Validate classifications against each independent IRQ0 checkpoint."""
    if not cpu.get("wake"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-tick:")]
    wakes = [s for s in text.splitlines() if s.startswith("cpu-wake:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(wakes) == len(entries) <= 24:
        return None
    keys = ("clear", "sleep_only", "other_due", "veto", "ready", "net", "io", "clear_long", "sleep_long")
    previous = (0,)*len(keys)
    last_timer = 0
    samples = []
    for i, (row, wake, entry) in enumerate(zip(rows, wakes, entries)):
        m = re.fullmatch(r'cpu-tick: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){8})', row)
        if not m or int(m[1]) != i:
            return None
        counts = tuple(map(int, m[2].split(',')))
        # Wake and entry formats were already verified by air71_wake_result.
        timer = int(wake.split("lines=")[1].split(",")[0])
        stamp = int(entry.split("sample_us=")[1].split()[0])
        delta = [v-old for v,old in zip(counts, previous)]
        if min(delta) < 0 or sum(delta[:4]) != timer-last_timer:
            return None
        if not max(delta[4:7]) <= delta[3] <= sum(delta[4:7]):
            return None
        if delta[7] > delta[0] or delta[8] > delta[1]:
            return None
        samples.append((stamp, counts))
        previous, last_timer = counts, timer
    phases = {}
    for phase in cpu["phases"]:
        selected = [v for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        phases[phase["name"]] = {key: b-a for key,a,b in zip(keys, selected[0], selected[-1])}
    return dict(phases=phases, scope="Observed waits at HLT timer returns only. No ticks skipped.")


@capture_input
def air71_usb_result(text, cpu):
    """Worker turns are independent of timer returns, including under load."""
    if not cpu.get("ticks"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-usb:")]
    ticks = [s for s in text.splitlines() if s.startswith("cpu-tick:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(ticks) == len(entries) <= 24:
        return None
    keys = ("due", "alone", "with_sleep", "passes", "quiet", "events", "transfers",
            "hid", "pad", "storage", "hub", "submits", "hub_requests", "repeat_armed",
            "repeat_due", "guarded")
    previous = (0,)*len(keys)
    last_other = last_veto = 0
    samples = []
    for i, (row, tick, entry) in enumerate(zip(rows, ticks, entries)):
        m = re.fullmatch(r'cpu-usb: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){15})', row)
        if not m or int(m[1]) != i:
            return None
        counts = tuple(map(int, m[2].split(',')))
        delta = [v-old for v,old in zip(counts, previous)]
        if min(delta) < 0 or max(counts) >= 2**64:
            return None
        due, alone, shared, passes, quiet, events, transfers = delta[:7]
        # Validated by air71_tick_result. USB can coincide with a veto.
        other, veto = map(int, tick.split("counts=")[1].split(",")[2:4])
        if not alone+shared <= due <= other-last_other + veto-last_veto or alone+shared > other-last_other:
            return None
        if not sum(delta[7:11]) <= transfers <= events or delta[14] > delta[13]:
            return None
        active = passes-quiet
        if not max(delta[12], delta[15]) <= active <= events+sum(delta[11:]):
            return None
        if not active and (events or any(delta[11:])):
            return None
        samples.append((int(entry.split("sample_us=")[1].split()[0]), counts))
        previous, last_other, last_veto = counts, other, veto
    phases = {}
    for phase in cpu["phases"]:
        selected = [v for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        values = {key: b-a for key,a,b in zip(keys, selected[0], selected[-1])}
        if not values["passes"]:
            return None
        phases[phase["name"]] = values
    return dict(phases=phases, scope="CPU0 timer deadlines and completed worker passes, no causal pairing.")


@capture_input
def air71_hub_result(text, cpu):
    """All internal hub status completions, including other event consumers."""
    if not cpu.get("usb"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-hub:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(entries) <= 24:
        return None
    keys = ("requests", "slowed", "deferred", "replies", "changed", "connection",
            "flagged", "errors", "timeouts")
    previous = (0,)*len(keys)
    seen = 0
    ports = (0,0,0)
    samples = []
    for i, (row, entry) in enumerate(zip(rows, entries)):
        m = re.fullmatch(r'cpu-hub: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){8}) '
                         r'ports=([0-7]),([0-9]{1,10}(?:,[0-9]{1,10}){2})', row)
        if not m or int(m[1]) != i:
            return None
        counts = tuple(map(int, m[2].split(',')))
        mask = int(m[3])
        current = tuple(map(int, m[4].split(',')))
        delta = [v-old for v,old in zip(counts, previous)]
        if min(delta) < 0 or max(counts) >= 2**64 or max(current) >= 2**32 or seen & ~mask:
            return None
        requests, slowed, deferred, replies, changed, connection, flagged, errors, timeouts = delta
        # At most one outstanding asynchronous status transaction per hub.
        if slowed > requests or abs(requests-replies-errors) > 1 or abs(counts[0]-counts[3]-counts[7]) > 1:
            return None
        if connection > changed or changed+(mask^seen).bit_count() > replies or flagged > replies:
            return None
        if sum(a!=b for j,(a,b) in enumerate(zip(ports,current)) if seen & (1<<j)) > changed:
            return None
        if any(v and not mask & (1<<j) for j,v in enumerate(current)):
            return None
        if (slowed or deferred) and (mask!=7 or previous[4] or previous[7] or previous[8]):
            return None
        stamp = int(entry.split("sample_us=")[1].split()[0])
        samples.append((stamp, counts))
        previous, seen, ports = counts, mask, current
    phases = {}
    for phase in cpu["phases"]:
        selected = [(t,v) for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        start, first = selected[0]
        end, last = selected[-1]
        if end <= start:
            return None
        values = {key: b-a for key,a,b in zip(keys, first, last)}
        values["covered_us"] = end-start
        phases[phase["name"]] = values
    idle, recovery = phases["idle"], phases["recovery"]
    # Five 100 Hz ticks per request. Allow endpoint rounding and clock skew.
    lower_rate = (recovery["requests"] * idle["covered_us"] < idle["requests"] * recovery["covered_us"]
                  and recovery["requests"] <= 1 + recovery["covered_us"] // 49000)
    compared = (seen == 7 and lower_rate and
                all(not phases[p][k] for p in ("idle","load") for k in ("slowed","deferred")) and
                recovery["slowed"] == recovery["requests"] > 0 and recovery["deferred"] > 0 and
                not previous[4] and not previous[7] and not previous[8])
    return dict(phases=phases, totals=dict(zip(keys, previous)), seen=seen, last_status=ports,
                comparison_complete=compared)


@capture_input
def air71_wait_result(text, cpu):
    """Separate whole-workload sleep calls from sampled system-wide deadlines."""
    if not cpu.get("hub") or not cpu.get("usb"):
        return None
    workload = [s for s in text.splitlines() if s.startswith("cpu-sleeps:")]
    if len(workload) != 1:
        return None
    m = re.fullmatch(r'cpu-sleeps: v=1 idle_ticks=1 recovery_ticks=5 calls=([1-9][0-9]{0,4}),0,([1-9][0-9]{0,4})', workload[0])
    if not m:
        return None
    idle_calls, recovery_calls = map(int, m.groups())
    rows = [s for s in text.splitlines() if s.startswith("cpu-waits:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    usb = [s for s in text.splitlines() if s.startswith("cpu-usb:")]
    if not 0 < len(rows) == len(entries) == len(usb) <= 24:
        return None
    keys = ("short_blocks", "short_due", "extended", "on_time", "late", "early")
    previous = (0,)*len(keys)
    samples = []
    for i, (row, entry, worker) in enumerate(zip(rows, entries, usb)):
        m = re.fullmatch(r'cpu-waits: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){5})', row)
        if not m or int(m[1]) != i:
            return None
        counts = tuple(map(int, m[2].split(',')))
        if max(counts) >= 2**64 or any(a>b for a,b in zip(previous, counts)):
            return None
        quiet = int(worker.split("counts=")[1].split(",")[4])
        if counts[1] > counts[0] or not 0 <= counts[2]-sum(counts[3:]) <= 1 or counts[2] > quiet:
            return None
        samples.append((int(entry.split("sample_us=")[1].split()[0]), counts))
        previous = counts
    phases = {}
    for phase in cpu["phases"]:
        selected = [v for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        phases[phase["name"]] = {k: b-a for k,a,b in zip(keys, selected[0], selected[-1])}
    idle, recovery = phases["idle"], phases["recovery"]
    compared = (cpu["hub"]["comparison_complete"] and idle_calls > recovery_calls and
                idle["short_due"] > 0 and not idle["extended"] and not phases["load"]["extended"] and
                recovery["extended"] > 0 and recovery["on_time"] > 0 and not previous[5])
    return dict(phases=phases, idle_calls=idle_calls, recovery_calls=recovery_calls,
                comparison_complete=compared)


@capture_input
def air71_forecast_result(text, cpu):
    """Cross-check clear IRQ0 observations and non-overlapping forecasts."""
    if not cpu.get("ticks"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-forecast:")]
    ticks = [s for s in text.splitlines() if s.startswith("cpu-tick:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(ticks) == len(entries) <= 24:
        return None
    keys = ("gap1", "gap2", "gap3", "gap4", "gap5", "farther", "absent", "max_gap",
            "issued", "matched", "interrupted", "busy", "changed", "late", "timed",
            "error_sum_us", "max_early_us", "max_late_us", "over_1ms")
    previous = (0,)*len(keys)
    samples = []
    for i, (row, tick, entry) in enumerate(zip(rows, ticks, entries)):
        m = re.fullmatch(r'cpu-forecast: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){18})', row)
        if not m or int(m[1]) != i:
            return None
        c = tuple(map(int, m[2].split(',')))
        delta = [v-old for v,old in zip(c, previous)]
        if min(delta) < 0 or max(c) >= 2**64:
            return None
        # Tick and entry records have passed the earlier wake and tick checks.
        t = list(map(int, tick.split("counts=")[1].split(",")))
        if sum(c[:7]) != t[0] or sum(c[3:7]) != t[7]:
            return None
        peak = max((j+1 for j,n in enumerate(c[:6]) if n), default=0)
        if (c[7] < peak if c[5] else c[7] != peak):
            return None
        if delta[8] > sum(delta[:6]) or c[8]-sum(c[9:14]) not in (0,1):
            return None
        if delta[18] > delta[14] or delta[14] > delta[9] or delta[15] < 1001*delta[18]:
            return None
        if max(c[16:18]) > c[15] or delta[15] > delta[14]*max(c[16:18]):
            return None
        if bool(c[18]) != (max(c[16:18]) > 1000):
            return None
        samples.append((int(entry.split("sample_us=")[1].split()[0]), c))
        previous = c
    phases = {}
    for phase in cpu["phases"]:
        selected = [v for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        # Peaks are capture-wide high-water marks, never subtract them.
        phases[phase["name"]] = {k:b-a for k,a,b in zip(keys, selected[0], selected[-1])
                                 if not k.startswith("max_")}
    totals = dict(zip(keys, previous))
    totals["pending"] = previous[8]-sum(previous[9:14])
    return dict(phases=phases, totals=totals,
                timed_comparison=totals["timed"] > 0 and totals["timed"] == totals["matched"])


@capture_input
def air71_preidle_result(text, cpu):
    """Check two-HLT predictions against the independent post-IRQ forecast."""
    if not cpu.get("forecast"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-preidle:")]
    forecasts = [s for s in text.splitlines() if s.startswith("cpu-forecast:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-idle-entry:")]
    if not 0 < len(rows) == len(forecasts) == len(entries) <= 24:
        return None
    keys = ("issued", "clear", "reentered", "matched", "interrupted", "switched",
            "busy", "changed", "wrong_tick", "timed", "span_error_us", "max_error_us",
            "remaining_sum_us", "shortest_us", "longest_us", "under_20ms", "under_19ms")
    previous = (0,)*len(keys)
    samples = []
    for i, (row, forecast, entry) in enumerate(zip(rows, forecasts, entries)):
        m = re.fullmatch(r'cpu-preidle: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){16})', row)
        if not m or int(m[1]) != i:
            return None
        c = tuple(map(int, m[2].split(',')))
        delta = [v-old for v,old in zip(c, previous)]
        if max(c) >= 2**64 or any(v<0 for k,v in enumerate(delta) if k!=13):
            return None
        # The forecast and entry rows have already passed their own checks.
        f = list(map(int, forecast.split("counts=")[1].split(",")))
        if not c[0] >= c[1] >= c[2] >= c[3] >= c[9] or c[1]>f[0] or c[3]>f[9]:
            return None
        if c[0]-sum(c[3:9]) not in (0,1) or delta[9]>delta[3]:
            return None
        if not delta[16] <= delta[15] <= delta[9]:
            return None
        if not c[11] <= c[10] or delta[10] > delta[9]*c[11]:
            return None
        if not c[9] and any(c[10:]):
            return None
        if c[9] and (not 0 < c[13] <= c[14] or (previous[9] and delta[13]>0)):
            return None
        if not c[13]*delta[9] <= delta[12] <= c[14]*delta[9]:
            return None
        if c[9] and (bool(c[15]) != (c[13]<20000) or bool(c[16]) != (c[13]<19000)):
            return None
        if not delta[9] and (delta[11] or delta[13] or delta[14]):
            return None
        samples.append((int(entry.split("sample_us=")[1].split()[0]), c))
        previous = c
    phases = {}
    for phase in cpu["phases"]:
        selected = [v for t,v in samples if phase["start_us"] <= t <= phase["end_us"]]
        if len(selected) < 2:
            return None
        phases[phase["name"]] = {k:b-a for k,a,b in zip(keys, selected[0], selected[-1])
                                 if k not in ("max_error_us", "shortest_us", "longest_us")}
    totals = dict(zip(keys, previous))
    totals["pending"] = previous[0]-sum(previous[3:9])
    return dict(phases=phases, totals=totals,
                timed_comparison=totals["timed"] > 0 and totals["timed"] == totals["matched"])


def air71_program_result(text):
    """Masked startup countdowns plus the periodic readback after capture."""
    rows = [s for s in text.splitlines() if s.startswith("cpu-program:")]
    if len(rows) != 1:
        return None
    m = re.fullmatch(r'cpu-program: v=1 lead_us=200 budget_us=50 counts=([0-9]{1,20}(?:,[0-9]{1,20}){10})', rows[0])
    if not m:
        return None
    v = tuple(map(int, m[1].split(',')))
    period, refused, writes, expired, cost, peak, low, high, fault, periodic, running = v
    if (max(v) >= 2**64 or period >= 2**32 or refused > 2 or not expired <= writes <= 8 or
            fault > 9 or periodic > 1 or running > 1 or low > high or not peak <= cost <= peak*writes):
        return None
    passed = (period > 0 and refused == 2 and writes == expired == 8 and peak <= 50 and
              50 <= low <= high <= 250 and fault == 0 and periodic == running == 1)
    keys = ("period", "refused", "writes", "expired", "cost_sum_us", "cost_max_us",
            "min_lead_us", "max_lead_us", "fault", "periodic", "running")
    return dict(zip(keys, v), passed=passed)


def air71_delivery_result(text, *, paired=False):
    """Cross-check the live countdown against the masked calibration."""
    rows = [s for s in text.splitlines() if s.startswith("cpu-delivery:")]
    if len(rows) != 1:
        return None
    m = re.fullmatch(r'cpu-delivery: v=1 counts=([0-9]{1,20}(?:,[0-9]{1,20}){10})', rows[0])
    program = air71_program_result(text)
    if not m or not program:
        return None
    v = tuple(map(int, m[1].split(',')))
    count, budget, cost, delivered, elapsed, rearm, restored, subsequent, first, last, fault = v
    if (max(v) >= 2**64 or count >= 2**32 or delivered > 1 or restored > 1 or
            subsequent > 3 or fault > 9):
        return None
    budget_ok = 19000 <= budget <= 20000 if paired else 5000 <= budget <= 10000
    passed = (program["passed"] and not fault and budget_ok and
              0 < count == (budget-200)*program["period"]//10000 and cost <= 50 and
              delivered == restored == 1 and 50 <= budget-elapsed <= 250 and rearm <= 50 and
              subsequent == 3 and 9000 <= first <= 11000 and 9000 <= last <= 11000)
    keys = ("count", "budget_us", "cost_us", "delivered", "elapsed_us", "rearm_us",
            "restored", "subsequent", "first_period_us", "last_period_us", "fault")
    return dict(zip(keys, v), passed=passed)


def air71_halt_result(text, *, paired=False):
    """A timer delivery alone cannot prove a guarded HLT wake."""
    rows = [s for s in text.splitlines() if s.startswith("cpu-halt:")]
    if len(rows) != 1:
        return None
    m = re.fullmatch(r'cpu-halt: v=1 counts=([0-9]{1,20}(?:,[0-9]{1,20}){9})', rows[0])
    delivery = air71_delivery_result(text, paired=paired)
    if not m or not delivery:
        return None
    values = tuple(map(int, m[1].split(',')))
    edges, gap, age, entered, vector, resume, returned, invalid, clean, fault = values
    if (max(values) >= 2**64 or vector > 255 or fault > 6 or
            max(entered, resume, invalid, clean) > 1):
        return None
    passed = (delivery["passed"] and not fault and not invalid and edges == 2 and
              990000 <= gap <= 1010000 and age <= (25000 if paired else 15000) and vector == 32 and
              entered == resume == clean == 1 and 0 <= returned-delivery["elapsed_us"] <= 500)
    keys = ("rtc_edges", "gap_us", "age_us", "entered", "vector", "resume", "returned_us",
            "invalid", "clean", "fault")
    return dict(zip(keys, values), passed=passed)


def air71_pair_result(text):
    """Prove one physical sample advanced a full two-tick scheduler quantum."""
    rows = [s for s in text.splitlines() if s.startswith("cpu-pair:")]
    if len(rows) != 1:
        return None
    m = re.fullmatch(r'cpu-pair: v=1 counts=([0-9]{1,20}(?:,[0-9]{1,20}){8})', rows[0])
    halt = air71_halt_result(text, paired=True)
    delivery = air71_delivery_result(text, paired=True)
    if not m or not halt or not delivery:
        return None
    values = tuple(map(int, m[1].split(',')))
    start, target, credit, aligned, wake, samples, preemptions, expired, follow = values
    if max(values) >= 2**64 or max(credit, expired) > 1:
        return None
    passed = (halt["passed"] and start > 0 and target == wake == start+2 and
              credit == samples == preemptions == expired == 1 and follow == target+3 and
              0 <= aligned-delivery["budget_us"] <= 50 and
              aligned+delivery["rearm_us"] <= halt["returned_us"])
    keys = ("start", "target", "credit", "aligned_us", "wake", "samples", "preemptions",
            "expired", "follow")
    return dict(zip(keys, values), passed=passed)


def air71_repeat_result(text, cpu):
    """Compare bracketed recovery windows using physical IRQ and RAPL deltas."""
    rows = [s for s in text.splitlines() if s.startswith("cpu-repeat:")]
    windows = [s for s in text.splitlines() if s.startswith("cpu-window:")]
    if len(rows) != 1:
        return None
    m = re.fullmatch(r'cpu-repeat: v=1 counts=([0-9]{1,20}(?:,[0-9]{1,20}){9})', rows[0])
    if not m:
        return None
    values = tuple(map(int, m[1].split(',')))
    n, tries, skips, expired, edges, arm, rearm, lag, clean, fault = values
    if (max(values) >= 2**64 or n != len(windows) or n > 5 or clean > 1 or fault > 9 or
            not expired <= skips <= tries <= 512):
        return None
    keys = ("points", "attempts", "skips", "expired", "rtc_edges", "max_arm_us",
            "max_rearm_us", "max_lag_us", "clean", "fault")
    report = dict(zip(keys, values), passed=False, windows=[])
    points = []
    for i, line in enumerate(windows):
        match = re.fullmatch(r'cpu-window: i=([0-4]) counts=([0-9]{1,20}(?:,[0-9]{1,20}){8})', line)
        if not match or int(match[1]) != i:
            return None
        point = tuple(map(int, match[2].split(',')))
        if max(point) >= 2**64 or point[1] >= 2**32:
            return None
        points.append(point)
    if n != 5:
        return report
    recovery = [p for p in cpu.get("phases", []) if p["name"] == "recovery"]
    if (len(recovery) != 1 or not recovery[0]["power"] or
            not recovery[0]["start_us"] <= points[0][0] < points[-1][0] <= recovery[0]["end_us"]):
        return report
    valid = (not fault and clean and 0 < tries == skips == expired and
             max(arm, rearm, lag) <= 50 and points[-1][8] <= edges and
             points[0][6:8] == (0, 0) and points[-1][6:8] == (skips, expired))
    for mode, a, b in zip(("periodic", "paired", "paired", "periodic"), points, points[1:]):
        us, energy, ticks, irq, wakes, timer, saved, due, rtc = (y-x for x,y in zip(a,b))
        energy %= 2**32
        if (not 4500000 <= us <= 7500000 or not 0 < timer <= min(irq, wakes) or
                not 4 <= rtc <= 8 or not 0 < energy < 2**24 or
                abs(ticks*10000-us) > 30000 or not 0 <= saved <= irq):
            return report
        valid &= (irq+saved == ticks and saved == due and
                  (saved > 0 if mode == "paired" else saved == 0))
        report["windows"].append(dict(mode=mode, us=us, energy=energy, ticks=ticks,
                                      irq=irq, wakes=wakes, timer=timer, saved=saved, rtc=rtc))
    for mode in ("periodic", "paired"):
        group = [w for w in report["windows"] if w["mode"] == mode]
        us = sum(w["us"] for w in group)
        # phase_power already requires a 2^-14 joule package energy unit.
        report[mode] = dict(covered_us=us,
            package_mw=round(sum(w["energy"] for w in group)*10**9/(16384*us)),
            irq_hz=round(sum(w["irq"] for w in group)*10**6/us, 3),
            wakes_hz=round(sum(w["wakes"] for w in group)*10**6/us, 3))
    report["passed"] = bool(valid and cpu.get("pair") and cpu["pair"]["passed"])
    return report


@capture_input
def air71_plan_result(text, cpu):
    """Keep hardware programming evidence separate from pre-idle projections."""
    program = air71_program_result(text)
    if not program or not cpu.get("preidle"):
        return None
    rows = [s for s in text.splitlines() if s.startswith("cpu-plan:")]
    entries = [s for s in text.splitlines() if s.startswith("cpu-preidle:")]
    if not 0 < len(rows) == len(entries) <= 24:
        return None
    previous = (0,)*6
    last_timed = 0
    for i, (row, entry) in enumerate(zip(rows, entries)):
        m = re.fullmatch(r'cpu-plan: v=1 i=([0-9]{1,2}) counts=([0-9]{1,20}(?:,[0-9]{1,20}){5})', row)
        if not m or int(m[1]) != i:
            return None
        counts = tuple(map(int, m[2].split(',')))
        admitted, fallback, checked, unsafe, low, high = counts
        if max(counts) >= 2**64 or any(a<b for j,(a,b) in enumerate(zip(counts,previous)) if j!=4):
            return None
        p = list(map(int, entry.split("counts=")[1].split(",")))
        if admitted+fallback != p[0] or not unsafe <= checked <= min(admitted,p[9]) or p[9]-checked > fallback:
            return None
        checks = checked-previous[2]
        if unsafe-previous[3] > checks or checks > p[9]-last_timed:
            return None
        if (checked==unsafe and (low or high)) or (checked>unsafe and not 0<low<=high):
            return None
        if (previous[4] and low>previous[4]) or (not checks and counts[4:]!=previous[4:]):
            return None
        previous, last_timed = counts, p[9]
    keys = ("admitted", "fallback", "checked", "unsafe", "min_margin_us", "max_margin_us")
    return dict(program=program, projected=dict(zip(keys, previous)),
                passed=program["passed"] and checked>0 and not unsafe and not fallback)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('exit_log', type=Path)
    args = p.parse_args()
    print(json.dumps(load_result(args.exit_log.read_text()),indent=2))
