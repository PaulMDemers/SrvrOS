#!/usr/bin/env python3
"""Collect preserved native-desktop USB diagnostics after returning to Ubuntu."""
import argparse
import hashlib
import json
import re
import subprocess
import struct
import tempfile
from pathlib import Path
import hardware_test as host

SESSION = re.compile(r"session-[0-9a-f]{16}-[0-9a-f]{2}")
FILES = ("boot.log", "session-a.log", "session-b.log", "exit.log", "wifi-scan.log", "wifi-ui-begin.log")
# Default transport bound; the explicit held-radio capture below has its own bound.
# This transport ceiling does not establish capture completeness or acceptance.
MAX_LOG_BYTES = 1024 * 1024
RADIO_LOG_BYTES = 2 * 1024 * 1024
CAL5_LOG_BYTES = 4 * 1024 * 1024


def session_releases(text):
    """Use boot-option records, not commands or app text echoed into the log."""
    releases = set()
    for line in text.splitlines():
        record = next((p for p in ("cmdline: ", "desktop-trial: boot options=", "laptop-capture: boot options=") if line.startswith(p)), None)
        if record is None:
            continue
        for token in line[len(record):].split():
            prefix = "srvros.desktop-release="
            if token.startswith(prefix) and re.fullmatch(r"[0-9a-f]{16}", token[len(prefix):]):
                releases.add(token[len(prefix):])
    return sorted(releases)


def check_large_radio_identity(text, release, cal5_cleanup_capture):
    required={"srvros.desktop-release="+release,"srvros.wifi-held-channel=1","srvros.capture=wifi-firmware","srvros.capture-failure=reboot"}
    if cal5_cleanup_capture:
        required |= {"srvros.wifi-cal5-cleanup=1","srvros.wifi-cal5=1","srvros.wifi-stack5=1","srvros.wifi-stream5=1"}
    records=(line[len(prefix):].split() for line in text.splitlines()
             for prefix in ("cmdline: ","laptop-capture: boot options=") if line.startswith(prefix))
    if session_releases(text)!=[release] or not any(required.issubset(tokens) for tokens in records):
        raise ValueError("Large radio log lacks matching boot identity/profile")


def device_snapshot(line):
    if not line.startswith("workspace-devices: "):
        return None
    fields={}
    for token in line.split()[1:]:
        key,sep,value=token.partition("=")
        if not sep or not re.fullmatch(r"(?:-?[0-9]{1,20}|0x[0-9a-fA-F]{1,16})",value):
            return None
        fields[key]=int(value,16 if value.startswith("0x") else 10)
    for kind in ("audio","thermal","smc","pcm","power"):
        if kind+"_state" in fields and fields.get("monotonic_us",-1)>=0:
            return kind,fields
    return None


def device_summaries(text):
    latest={}
    for line in text.splitlines():
        parsed=device_snapshot(line)
        if parsed:
            kind,fields=parsed
            if kind not in latest or fields["monotonic_us"]>=latest[kind]["monotonic_us"]:
                latest[kind]=fields
    return latest


def battery_diagnostic(exit_text):
    """Complete runtime evidence, never automatic physical-value acceptance."""
    lines=exit_text.splitlines()
    finish="battery-capture: returned=yes clean=yes; physical accuracy NOT_TESTED"
    if lines.count(finish)!=1 or any(line.startswith(("battery: HALTED", "battery: FAILED", "battery: REFUSED")) for line in lines):return None
    complete=re.findall(r"^battery: PASS samples=5 notifications=([0-9]{1,20}) queries=([0-9]{1,20}) attached=([0-9]{1,20}) detached=([0-9]{1,20}) heap=0 errors=0 denied=0; physical accuracy NOT_TESTED$",exit_text,re.M)
    if len(complete)!=1 or complete[0][2]!=complete[0][3] or not int(complete[0][2]):return None
    held=[line for line in lines if line.startswith('battery: foreign-event held')]
    restored=[line for line in lines if line.startswith('battery: foreign-event restored')]
    handoffs=[]
    if held or restored:
        if len(held)!=len(restored) or not 1<=len(held)<=2:return None
        pending={}
        for line in held:
            h=re.fullmatch(r"battery: foreign-event held enable=(0x[0-9a-f]{1,16}) original=(0x[0-9a-f]{1,16})",line)
            if not h:return None
            port,original=map(lambda v:int(v,16),h.groups())
            if port in pending:return None
            pending[port]=(original,lines.index(line))
        for line in restored:
            r=re.fullmatch(r"battery: foreign-event restored enable=(0x[0-9a-f]{1,16}) original=(0x[0-9a-f]{1,16}) protected_writes=([0-9]{1,20})",line)
            if not r or not int(r[3]):return None
            port,original=int(r[1],16),int(r[2],16)
            if port not in pending:return None
            before,position=pending.pop(port)
            if original!=before or not position<lines.index(line)<next(i for i,row in enumerate(lines) if row.startswith('battery: PASS'))<lines.index(finish):return None
            handoffs.append({'enable_port':port,'original_enable':original,'protected_writes':int(r[3]),'restored':True})
        if pending:return None
    pattern=(r"^battery: sample=(?P<generation>[0-9]{1,20}) ac_present=(?P<ac>[01]) soc=(?P<soc>[0-9]{1,3}) "
             r"voltage_uv=(?P<voltage_uv>[0-9]{1,20}) current_ua=(?P<current_ua>-?[0-9]{1,20}) "
             r"capacity=(?P<capacity>[0-9]{1,20}) full=(?P<full>[0-9]{1,20}) unit=(?P<unit>[12]) "
             r"temp_mc=(?P<temperature_mc>-?[0-9]{1,12}) valid=(?P<valid>0x[0-9a-f]{1,16}) age_us=(?P<age_us>[0-9]{1,20}) "
             r"ac_us=(?P<ac_us>[0-9]{1,20}) start_us=(?P<start_us>[0-9]{1,20}) end_us=(?P<end_us>[0-9]{1,20})$")
    samples=[]
    for match in re.finditer(pattern,exit_text,re.M):
        sample={k:int(v,16 if k=='valid' else 10) for k,v in match.groupdict().items()}
        if sample['generation']!=len(samples)+1 or sample['soc']>100 or sample['valid']&11!=11 or \
           not 0<=sample['ac_us']<=sample['start_us']<=sample['end_us']<2**64 or \
           sample['age_us']>1000000 or (samples and sample['ac_us']<=samples[-1]['end_us']):return None
        sample['capacity_unit']='uAh' if sample['unit']==1 else 'uWh'
        samples.append(sample)
    if len(samples)!=5 or sum(line.startswith('battery: sample=') for line in lines)!=5:return None
    return {'runtime_complete':True,'physical_accuracy':'manual-pending','samples':samples,
            'queries':int(complete[0][1]),'notifications':int(complete[0][0]),'foreign_event':handoffs[0] if len(handoffs)==1 else None,'foreign_events':handoffs}


def air71_battery_identity(lines):
    identity = [line for line in lines if line.startswith("battery-native: matched ")]
    if len(identity) != 1 or not re.fullmatch(
            r"battery-native: matched Air7,1 EC=0x0*62/0x0*66 SCI=9 GPE=0x0*4e "
            r"IGDM=0x0*8ad03190 mode=0; foreign GPE66/GPE72 retained", identity[0]):
        return None
    return identity[0]


def air71_monitor_result(text, *, transitions=False):
    result = battery_home_transitions_result(text) if transitions else battery_home_desktop_result(text)
    identity = air71_battery_identity(text.splitlines())
    if not result or not identity or "battery-native: REFUSED" in text:
        return None
    if not (text.index("battery-workspace-hold: acquired ") < text.index(identity)
            < text.index("battery-home-return:")):
        return None
    return result


def air71_ac_result(text):
    result = battery_smbus_transitions_result(text)
    identity = air71_battery_identity(text.splitlines())
    if not result or not identity or "battery-native: REFUSED" in text:
        return None
    if not (text.index("battery-smbus-transitions: begin ") < text.index(identity)
            < text.index("battery-smbus-return:")):
        return None
    return result


def air71_smbus_result(text):
    result = battery_smbus_result(text)
    if not result:
        return None
    lines = text.splitlines()
    identity = air71_battery_identity(lines)
    if not identity or any(line.startswith("battery-native: REFUSED") for line in lines):
        return None
    rows = [line for line in lines if line.startswith("battery-air71:")]
    if len(rows) != 1:
        return None
    match = re.fullmatch(
        r"battery-air71: generation=(\d+) ac=1 soc=(\d+) voltage_uv=(\d+) current_ua=(-?\d+) "
        r"capacity=(\d+) full=(\d+) design=(\d+) unit=(\d+) temp_mc=(-?\d+) valid=(\d+)", rows[0])
    if not match:
        return None
    sample = dict(zip("generation soc voltage_uv current_ua capacity full design unit temp_mc valid".split(),
                      map(int, match.groups())))
    if (sample["generation"] != result["fresh_generation"] or sample["soc"] > 100 or
            not sample["voltage_uv"] or not sample["full"] or not sample["valid"]):
        return None
    if not (text.index("laptop-capture: battery media ") < text.index(identity) < text.index("battery-smbus: event=")
            < text.index("battery-native-smbus: outcome=") < text.index(rows[0]) < text.index("battery-smbus-capture:")):
        return None
    return dict(result, sample=dict(sample, ac=1))


def air71_battery_diagnostic(text):
    """First AC-connected run. Never infer gauge accuracy from completion."""
    result = battery_diagnostic(text)
    if not result or not all(sample['ac'] == 1 for sample in result['samples']):
        return None
    enables = {event['enable_port']: event['original_enable'] for event in result['foreign_events']}
    if enables != {0x189c: 0x40, 0x189e: 4}:
        return None
    lines = text.splitlines()
    identity = air71_battery_identity(lines)
    if not identity:
        return None
    parked = "laptop-capture: battery media parked=yes fault-reset=armed"
    done = "laptop-capture: completed=yes"
    if lines.count(parked) != 1 or lines.count(done) != 1:
        return None
    if any(line.startswith(("battery-native: REFUSED", "laptop-capture: completed=NO")) for line in lines):
        return None
    events = [lines.index(parked), lines.index(identity)]
    for prefix in ("battery: foreign-event held ", "battery: sample=", "battery: foreign-event restored ",
                   "battery: PASS ", "battery-capture: returned="):
        events.extend(i for i, line in enumerate(lines) if line.startswith(prefix))
    events.append(lines.index(done))
    if len(events) != 14 or events != sorted(events):
        return None
    return result


def battery_transitions(exit_text):
    """Compact end-of-run proof survives a long human wait and bounded log tail."""
    lines=exit_text.splitlines()
    finish='battery-transition-capture: returned=yes clean=yes; physical accuracy NOT_TESTED'
    if lines.count(finish)!=1 or any(row.startswith(('battery: HALTED','battery: FAILED','battery: REFUSED','battery-transition: INCOMPLETE','battery-transition-capture: returned=yes clean=NO')) for row in lines):return None
    passes=[row for row in lines if row.startswith('battery-transition: PASS')]
    if len(passes)!=1:return None
    match=re.fullmatch(r'battery-transition: PASS phases=3 samples=([0-9]{1,20}) notifications=([0-9]{1,20}) queries=([0-9]{1,20}) attached=([0-9]{1,20}) detached=([0-9]{1,20}) heap=0 errors=0 denied=0; retired=yes',passes[0])
    if not match:return None
    samples,notifications,queries,attached,detached=map(int,match.groups())
    if any(value>=2**64 for value in (samples,notifications,queries,attached,detached)):return None
    if samples<9 or not attached or attached!=detached or not lines.index(passes[0])<lines.index(finish):return None
    # v32 is the native image, with precisely these two configured leases. The
    # initial held records can age out; final exact restoration records cannot.
    restored=[row for row in lines if row.startswith('battery: foreign-event restored')]
    expected={0x189c:0x40,0x189e:4}
    if len(restored)!=2:return None
    for row in restored:
        m=re.fullmatch(r'battery: foreign-event restored enable=(0x[0-9a-f]{1,16}) original=(0x[0-9a-f]{1,16}) protected_writes=([0-9]{1,20})',row)
        if not m:return None
        port,original=int(m[1],16),int(m[2],16)
        if port not in expected or original not in (0,expected.pop(port)) or not int(m[3]) or lines.index(row)>lines.index(passes[0]):return None
    phases=[]
    keys={'accepted','stable','first_gen','last_gen','first_us','ac_us','start_us','end_us','relative_soc','voltage_uv','current_ua','capacity','full','design','unit','valid'}
    for row in (line for line in lines if line.startswith('battery-transition: accepted=')):
        tokens=row[len('battery-transition: '):].split();values={}
        for token in tokens:
            key,sep,value=token.partition('=')
            if not sep or key in values or not re.fullmatch(r'-?[0-9]{1,20}|0x[0-9a-f]{1,16}',value):return None
            values[key]=int(value,16 if value.startswith('0x') else 10)
        if set(values)!=keys or values['accepted']!=len(phases) or values['stable']!=3:return None
        if any(not 0<=v<2**64 for k,v in values.items() if k!='current_ua') or not -2**63<=values['current_ua']<2**63:return None
        if not 1<=values['first_gen'] or values['last_gen']!=values['first_gen']+2 or values['last_gen']>samples:return None
        if not 0<values['first_us']<=values['ac_us']<=values['start_us']<=values['end_us']:return None
        if values['relative_soc']>100 or values['valid']&15!=15 or values['unit'] not in (1,2) or not values['voltage_uv'] or not values['full']:return None
        if (values['accepted']==1 and values['current_ua']>=0) or (values['accepted']!=1 and values['current_ua']<0):return None
        if phases and (values['first_gen']<=phases[-1]['last_gen'] or values['first_us']<=phases[-1]['end_us']):return None
        if lines.index(row)>lines.index(passes[0]):return None
        phases.append(values)
    if len(phases)!=3:return None
    return {'runtime_complete':True,'transition_complete':True,'physical_accuracy':'manual-pending',
            'samples':samples,'queries':queries,'notifications':notifications,'phases':phases}


def battery_service_result(exit_text):
    """v33 bounded native reader/lifecycle proof, not desktop acceptance."""
    lines=exit_text.splitlines()
    finish='battery-service-capture: returned=yes clean=yes; physical accuracy NOT_TESTED'
    if lines.count(finish)!=1 or any(row.startswith(('battery: HALTED','battery: FAILED','battery: REFUSED',
        'battery-service-test: FAIL','battery-service-capture: returned=yes clean=NO')) for row in lines):return None
    passes=[row for row in lines if row.startswith('battery-service-test: PASS')]
    if len(passes)!=1:return None
    m=re.fullmatch(r'battery-service-test: PASS reads=(\d{1,20}) busy_reads=(\d{1,20}) max_read_us=(\d{1,20}) stale=0 recovered=0 stop_timeout=([01]) epochs=3; retired=yes',passes[0])
    if not m or lines.index(passes[0])>=lines.index(finish):return None
    reads,busy,maximum,timed_out=map(int,m.groups())
    if not 1000<=reads<2**64 or not 0<busy<=reads or maximum>=2**64:return None
    leases={};retired=[];retired_at={};summary_at=lines.index(passes[0])
    for i,row in enumerate(lines):
        if row.startswith('battery: foreign-event restored'):
            m=re.fullmatch(r'battery: foreign-event restored enable=(0x[0-9a-f]{1,16}) original=(0x[0-9a-f]{1,16}) protected_writes=(\d{1,20})',row)
            if not m:return None
            port,original,writes=int(m[1],16),int(m[2],16),int(m[3])
            masks={0x189c:0x40,0x189e:4}
            if i>=summary_at or port not in masks or port in leases or original not in (0,masks[port]) or not 0<writes<2**64:return None
            leases[port]=original
        if row.startswith('battery-service: retired'):
            m=re.fullmatch(r'battery-service: retired epoch=(\d{1,20}) attempts=(\d{1,20}) rejected=0 queries=(\d{1,20}) notifications=(\d{1,20}) attached=(\d{1,20}) detached=(\d{1,20}) heap=0 errors=0 denied=0',row)
            if not m or i>=summary_at or set(leases)!={0x189c,0x189e}:return None
            epoch,attempts,queries,notifications,attached,detached=map(int,m.groups())
            if any(n>=2**64 for n in (epoch,attempts,queries,notifications,attached,detached)) or not attached or attached!=detached:return None
            retired.append(dict(epoch=epoch,attempts=attempts,queries=queries,notifications=notifications))
            retired_at[epoch]=i
            leases={}
    if leases or [r['epoch'] for r in retired] not in ([2,3],[1,2,3]):return None
    samples=[row for row in lines if row.startswith('battery-service-test: sample ')]
    if len(samples)!=1 or lines.index(samples[0])>=retired_at[2]:return None
    values={}
    for token in samples[0].removeprefix('battery-service-test: sample ').split():
        key,sep,value=token.partition('=')
        if not sep or key in values or not re.fullmatch(r'-?\d{1,20}',value):return None
        values[key]=int(value)
    if set(values)!={'epoch','generation','flags','age_us','ac_us','start_us','end_us','relative_soc','voltage_uv','current_ua','capacity','full','design','unit','valid'}:return None
    if any(not 0<=v<2**64 for k,v in values.items() if k!='current_ua') or not -2**63<=values['current_ua']<2**63:return None
    if values['epoch']!=2 or not 5<=values['generation']<=retired[-2]['attempts']:return None
    if values['flags']&3!=3 or values['flags']&4 or values['flags']&~31 or values['age_us']>6000000:return None
    if not 0<values['ac_us']<=values['start_us']<=values['end_us']:return None
    if values['relative_soc']>100 or not values['voltage_uv'] or not values['full'] or values['unit'] not in (1,2) or values['valid']&15!=15:return None
    return dict(runtime_complete=True,reader_complete=True,reads=reads,busy_reads=busy,
                max_read_us=maximum,stop_wait_timed_out=bool(timed_out),lifetimes=retired,
                sample=values,physical_accuracy='manual-pending',desktop_acceptance='pending')


def battery_usb_read_result(exit_text,require_service=True):
    """v34 raw USB reads with writes revoked; never write/input acceptance."""
    if require_service and battery_service_result(exit_text) is None:return None
    lines=exit_text.splitlines()
    rows=[row for row in lines if row.startswith('battery-usb-read:')]
    if len(rows)!=1:return None
    match=re.fullmatch(r'battery-usb-read: PASS reads=(\d{1,20}) commands=(\d{1,20}) busy_reads=(\d{1,20}) progress_bursts=(\d{1,20}) bursts=(\d{1,20}) max_burst_us=(\d{1,20}) bytes_per_read=4096 writes=0; retired=yes',rows[0])
    if not match:return None
    reads,commands,busy,progress,bursts,maximum=map(int,match.groups())
    if any(n>=2**64 for n in (reads,commands,busy,progress,bursts,maximum)):return None
    if not 0<busy<=reads<=commands or not 0<progress<=bursts<=reads or maximum<250000:return None
    summaries=[row for row in lines if row.startswith('battery-service-test: PASS reads=')]
    if len(summaries)!=1 or lines.index(rows[0])>=lines.index(summaries[0]):return None
    return dict(read_complete=True,reads=reads,commands=commands,busy_reads=busy,
                progress_bursts=progress,bursts=bursts,max_burst_us=maximum,
                bytes_per_read=4096,writes=0,write_acceptance='pending',input_acceptance='pending')


def battery_usb_write_result(exit_text,require_service=True):
    """Bounded scratch data writes/flushes; no filesystem-mutation acceptance."""
    if require_service and battery_service_result(exit_text) is None:return None
    lines=exit_text.splitlines()
    prepared=[r for r in lines if r.startswith('workspace-scratch: prepared ')]
    revoked=[r for r in lines if r.startswith('workspace-scratch: revoked ')]
    rows=[r for r in lines if r.startswith('battery-usb-write:')]
    summaries=[r for r in lines if r.startswith('battery-service-test: PASS reads=')]
    if any(len(r)!=1 for r in (prepared,revoked,rows,summaries)):return None
    extent=re.fullmatch(r'workspace-scratch: prepared path=(/work/srvros-work/battery-io-[0-9a-f]{16}\.bin) raw_offset=(\d{1,20}) bytes=4096; unmounted=yes aliases=revoked',prepared[0])
    proof=re.fullmatch(r'battery-usb-write: PASS cycles=(\d{1,20}) commands=(\d{1,20}) busy_cycles=(\d{1,20}) progress_bursts=(\d{1,20}) bursts=(\d{1,20}) max_burst_us=(\d{1,20}) bytes_per_cycle=4096; retired=yes revoked=yes',rows[0])
    if not extent or not proof or revoked[0]!='workspace-scratch: revoked clean=yes':return None
    cycles,commands,busy,progress,bursts,maximum=map(int,proof.groups());offset=int(extent[2])
    if any(n>=2**64 for n in (cycles,commands,busy,progress,bursts,maximum,offset)):return None
    if not 0<busy<=cycles or commands<cycles*3 or not 0<progress<=bursts<=cycles or maximum<250000 or not offset or offset%512:return None
    if not lines.index(prepared[0])<lines.index(revoked[0])<lines.index(rows[0])<lines.index(summaries[0]):return None
    return dict(write_complete=True,cycles=cycles,commands=commands,busy_cycles=busy,
                progress_bursts=progress,bursts=bursts,max_burst_us=maximum,
                path=extent[1],raw_offset=offset,bytes_per_cycle=4096,
                filesystem_mutation_acceptance='pending',input_acceptance='pending')


def battery_filesystem_profile(lines, cycles, slowest, maximum):
    """Validate callback wall times; these include admitted service execution."""
    headers=[r for r in lines if r.startswith('battery-filesystem-profile:')]
    rows=[r for r in lines if r.startswith('battery-filesystem-phase:')]
    if len(headers)!=1 or len(rows)!=4:return None
    number=r'(\d{1,20})'
    header=re.fullmatch('battery-filesystem-profile: cycle='+number+' step='+number+
                        ' elapsed_us='+number+' io_us='+number,headers[0])
    if not header:return None
    cycle,step,elapsed,io_us=map(int,header.groups())
    if not 0<=cycle<cycles or step!=slowest or not 0<elapsed<=maximum or io_us>elapsed:return None
    phases={};total=0
    fields=('phase','reads','read_bytes','read_us','read_max_us','writes',
            'write_bytes','write_us','write_max_us','flushes','flush_us','flush_max_us')
    pattern='battery-filesystem-phase: '+' '.join(k+'='+number for k in fields)
    for row in rows:
        match=re.fullmatch(pattern,row)
        if not match:return None
        values=list(map(int,match.groups()))
        if any(v>=2**64 for v in values):return None
        sample=dict(zip(fields,values));phase=sample.pop('phase')
        if phase>=4 or phase in phases:return None
        for op,count_key in (('read','reads'),('write','writes'),('flush','flushes')):
            count=sample[count_key];duration=sample[op+'_us'];peak=sample[op+'_max_us']
            if not peak<=duration<=count*peak or (not count and peak):return None
            if op!='flush':
                size=sample[op+'_bytes']
                if (not count and size) or (count and (size<count*512 or size%512)):return None
            total+=duration
        phases[phase]=sample
    if total!=io_us or any(lines.index(r)<=lines.index(headers[0]) for r in rows):return None
    names=('metadata','allocation','data','free')
    return dict(cycle=cycle,step=step,elapsed_us=elapsed,io_us=io_us,
                other_us=elapsed-io_us,phases={names[k]:phases[k] for k in range(4)},
                scope='callback wall time includes admitted services; not CPU or input latency')


def battery_filesystem_result(exit_text, require_service=True, desktop=False):
    """Completion of the isolated image workload, not general desktop acceptance."""
    if require_service and battery_service_result(exit_text) is None:return None
    lines=exit_text.splitlines()
    prepared=[r for r in lines if r.startswith('workspace-image: prepared ')]
    revoked=[r for r in lines if r.startswith('workspace-image: revoked ')]
    rows=[r for r in lines if r.startswith('battery-filesystem:')]
    summaries=[r for r in lines if r.startswith('battery-text-load: PASS ' if desktop else 'battery-service-test: PASS reads=')]
    if any(len(r)!=1 for r in (prepared,revoked,rows,summaries)):return None
    extent=re.fullmatch(r'workspace-image: prepared path=/work/srvros-work/battery-fs.img raw_offset=(\d{1,20}) bytes=16777216; unmounted=yes aliases=revoked',prepared[0])
    proof=re.fullmatch(r'battery-filesystem: PASS cycles=(\d{1,20}) commands=(\d{1,20}) busy_cycles=(\d{1,20}) progress_bursts=(\d{1,20}) bursts=(\d{1,20}) max_burst_us=(\d{1,20}) elapsed_us=(\d{1,20})(?: steps=(\d{1,20}) max_step_us=(\d{1,20}) slowest_step=(\d{1,20}))?(?: profile=(1))?; retired=yes revoked=yes',rows[0])
    if not extent or not proof or revoked[0]!='workspace-image: revoked clean=yes':return None
    cycles,commands,busy,progress,bursts,maximum,elapsed=map(int,proof.groups()[:7]);offset=int(extent[1])
    if any(n>=2**64 for n in (cycles,commands,busy,progress,bursts,maximum,elapsed,offset)):return None
    if cycles<2 or not 0<busy<=cycles or commands<cycles*3 or not 0<progress<=bursts or not maximum or elapsed<60000000 or not offset or offset%512:return None
    stepped={}
    if proof[8] is not None:
        steps,step_us,slowest=map(int,proof.groups()[7:10])
        if steps>=2**64 or steps!=cycles*18 or bursts!=steps or not 0<step_us<=maximum or slowest>=18:return None
        stepped=dict(steps=steps,max_step_us=step_us,slowest_step=slowest)
    elif bursts>cycles or maximum<250000:return None
    if not lines.index(prepared[0])<lines.index(revoked[0])<lines.index(rows[0])<lines.index(summaries[0]):return None
    profile_lines=[r for r in lines if r.startswith(('battery-filesystem-profile:', 'battery-filesystem-phase:'))]
    if proof[11] is not None:
        if not stepped:return None
        profile=battery_filesystem_profile(lines,cycles,slowest,step_us)
        if not profile or any(not lines.index(rows[0])<lines.index(r)<lines.index(summaries[0]) for r in profile_lines):return None
        stepped['profile']=profile
    elif profile_lines:return None
    return dict(isolated_complete=True,cycles=cycles,commands=commands,busy_cycles=busy,
                progress_bursts=progress,bursts=bursts,max_burst_us=maximum,elapsed_us=elapsed,
                **stepped,raw_offset=offset,bytes=16777216,input_acceptance='pending',desktop_acceptance='pending')


def verify_battery_image(workspace, proof, saved, verifier=None):
    from battery_filesystem_image import verify, SIZE
    from exfat_test_image import check_clean_image
    source=workspace/'battery-fs.img'
    if source.is_symlink() or not source.is_file() or source.stat().st_size!=SIZE:
        raise ValueError('Missing or unsafe battery filesystem image')
    with source.open('rb') as stream:data=stream.read(SIZE+1)
    if len(data)!=SIZE:raise ValueError('Battery filesystem image changed while reading')
    try:
        if verifier is None:verify(data,proof['cycles'])
        else:verifier(data)
    except (AssertionError,ValueError,KeyError,IndexError,StopIteration) as error:
        raise ValueError('Battery filesystem contents do not match completed cycles') from error
    target=saved/'battery-filesystem.exfat';target.write_bytes(data)
    if target.read_bytes()!=data:raise OSError('Battery filesystem image copy failed')
    (saved/'battery-filesystem-fsck.txt').write_text(check_clean_image(target))
    driver=Path(__file__).resolve().parents[1]/'build/tests/exfat-driver'
    result=subprocess.run([str(driver),str(target),'allocation-check'],capture_output=True,text=True)
    (saved/'battery-filesystem-allocation.txt').write_text(result.stdout+result.stderr)
    if result.returncode:raise ValueError('Battery filesystem allocation check failed')
    return hashlib.sha256(data).hexdigest()


def verify_battery_scratch(workspace,proof):
    """Read only the strictly named, fixed-size diagnostic file from this volume."""
    name=proof['path'].removeprefix('/work/srvros-work/')
    if not re.fullmatch(r'battery-io-[0-9a-f]{16}\.bin',name):raise ValueError('Invalid scratch filename')
    source=workspace/name
    if source.is_symlink() or not source.is_file() or source.stat().st_size!=4096:
        raise ValueError('Missing or unsafe scratch payload')
    with source.open('rb') as stream:data=stream.read(4097)
    if data!=bytes((i+proof['cycles']-1)&255 for i in range(4096)):
        raise ValueError('Scratch payload does not match completed cycles')
    return data


def idle_sample(exit_text):
    records=re.findall(r"^idle-capture: elapsed_us=([0-9]{1,20}) sampled_ticks=([0-9]{1,20}) idle_ticks=([0-9]{1,20}) switches=([0-9]{1,20}) preemptions=([0-9]{1,20}) completed=yes$",exit_text,re.M)
    if len(records)!=1:return None
    elapsed,total,idle,switches,preemptions=map(int,records[0])
    if elapsed<59000000 or total==0 or idle>total:return None
    return {"elapsed_us":elapsed,"sampled_ticks":total,"idle_ticks":idle,
            "idle_sample_percent":round(100*idle/total,2),"switches":switches,
            "preemptions":preemptions,"scope":"console with periodic device and USB logging; not power or desktop acceptance"}


def desktop_idle_sample(exit_text):
    records=re.findall(r"^desktop-idle: elapsed_us=([0-9]{1,20}) sampled_ticks=([0-9]{1,20}) idle_ticks=([0-9]{1,20}) switches=([0-9]{1,20}) preemptions=([0-9]{1,20}) frames=([0-9]{1,20}) fb_bytes=([0-9]{1,20}) measured=yes$",exit_text,re.M)
    from posix_capture_result import capture_result as posix_result
    returned=("desktop-idle-capture: returned=yes clean=yes" in exit_text.splitlines() or
              posix_result(exit_text) is not None)
    if len(records)!=1 or exit_text.splitlines().count("desktop-idle: completed=yes screenshot=yes")!=1 or \
       not returned or "deskd: FAIL" in exit_text:return None
    elapsed,total,idle,switches,preemptions,frames,fb_bytes=map(int,records[0])
    if elapsed<59000000 or not total or idle>total:return None
    return {"elapsed_us":elapsed,"sampled_ticks":total,"idle_ticks":idle,
            "idle_sample_percent":round(100*idle/total,2),"switches":switches,
            "preemptions":preemptions,"frames":frames,"framebuffer_bytes":fb_bytes,
            "scope":"CPU0 scheduler samples with Text open and periodic device/USB logs; not energy or interactive acceptance"}


def desktop_worker_sample(exit_text):
    from scheduler_activity import worker_activity
    idle=desktop_idle_sample(exit_text)
    windows=re.findall(r"^desktop-idle-window: start_us=([0-9]{1,20}) end_us=([0-9]{1,20})$",exit_text,re.M)
    if not idle or len(windows)!=1:return None
    start,end=map(int,windows[0])
    if end-start!=idle["elapsed_us"]:return None
    return worker_activity(exit_text,start,end)


def desktop_logger_cost(exit_text):
    from workspace_cost import logger_cost
    idle=desktop_idle_sample(exit_text)
    windows=re.findall(r"^desktop-idle-window: start_us=([0-9]{1,20}) end_us=([0-9]{1,20})$",exit_text,re.M)
    if not idle or len(windows)!=1:return None
    start,end=map(int,windows[0])
    if end-start!=idle["elapsed_us"]:return None
    return logger_cost(exit_text,start,end)


def power_idle_sample(exit_text):
    """Derive only the covered interval inside a completed desktop idle window.

    Sampling continues during screenshot writes. Those later measurements must
    not masquerade as idle energy. Missing/refused/invalid telemetry yields None.
    """
    idle=desktop_idle_sample(exit_text)
    window=re.findall(r"^desktop-idle-window: start_us=([0-9]{1,20}) end_us=([0-9]{1,20})$",exit_text,re.M)
    if not idle or len(window)!=1:return None
    start,end=map(int,window[0])
    if not 0<=start<end<2**64 or end-start!=idle["elapsed_us"]:return None
    samples={}
    required=("flags","energy_shift","nominal_mhz","sample_us","interval_us","samples","rejected","energy","aperf","mperf","monotonic_us")
    for line in exit_text.splitlines():
        parsed=device_snapshot(line)
        if not parsed or parsed[0]!="power":continue
        s=parsed[1]
        if any(k not in s for k in required):return None
        at=s["sample_us"]
        if at<start or s["monotonic_us"]>end:continue
        if s["power_state"]!=2 or s["flags"]!=3 or s["energy_shift"]!=14 or s["rejected"] or \
           not 0<s["nominal_mhz"]<=6400 or s["nominal_mhz"]%100 or not 100000<=s["interval_us"]<=5000000 or \
           not 0<=s["monotonic_us"]-at<=3000000 or not 0<=s["energy"]<2**32 or \
           any(not 0<=s[k]<2**64 for k in ("aperf","mperf","samples")):return None
        if at in samples and any(samples[at].get(k)!=v for k,v in s.items() if k!="monotonic_us"):return None
        samples[at]=s
    ordered=sorted(samples.values(),key=lambda s:s["sample_us"])
    if len(ordered)<3:return None
    first,last=ordered[0],ordered[-1];elapsed=last["sample_us"]-first["sample_us"]
    if elapsed<20000000:return None
    energy=0
    for a,b in zip(ordered,ordered[1:]):
        dt=b["sample_us"]-a["sample_us"]
        if not 0<dt<=20000000 or b["nominal_mhz"]!=first["nominal_mhz"] or \
           b["samples"]<=a["samples"] or b["aperf"]<a["aperf"] or b["mperf"]<a["mperf"]:return None
        uj=(((b["energy"]-a["energy"])&0xffffffff)*1000000)>>14
        if uj*1000//dt>100000:return None
        energy+=uj
    a=last["aperf"]-first["aperf"];m=last["mperf"]-first["mperf"]
    if not m:return None
    mhz=a*first["nominal_mhz"]//m
    if not 0<mhz<=6000:return None
    return {"start_us":first["sample_us"],"end_us":last["sample_us"],"covered_us":elapsed,
            "desktop_window_us":end-start,"checkpoints":len(ordered),"package_uj":energy,
            "average_package_mw":energy*1000//elapsed,"active_cpu0_mhz":mhz,
            "scope":"covered interval inside desktop idle; package energy and CPU0 active frequency, not whole-laptop power"}


def battery_overlap_recipe(exit_text, recipe):
    # Exact boot-option tokens, not a substring of another capture profile.
    from serial_records import complete_lines
    rows=complete_lines(exit_text.encode()).decode().splitlines()
    boots=[line for line in rows if line.startswith('laptop-capture: boot options=')]
    return len(boots)==1 and ('srvros.capture='+recipe) in boots[0].split('=',1)[1].split()


def battery_overlap_result(exit_text, text=False):
    from serial_records import complete_lines
    from battery_desktop_smoke import check_capture, check_text_capture
    recipe='battery-text' if text else 'battery-desktop'
    if not battery_overlap_recipe(exit_text,recipe):return None
    rows=complete_lines(exit_text.encode()).decode().splitlines()
    marker=recipe+'-capture: returned=yes clean=yes; physical accuracy NOT_TESTED'
    returns=[line for line in rows if line.startswith(recipe+'-capture:')]
    if returns!=[marker]:return None
    try:return (check_text_capture if text else check_capture)(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_desktop_result(exit_text):
    return battery_overlap_result(exit_text)


def battery_text_result(exit_text):
    return battery_overlap_result(exit_text,text=True)


def battery_load_result(exit_text):
    from serial_records import complete_lines
    from battery_desktop_smoke import check_load_capture
    if not battery_overlap_recipe(exit_text,'battery-load'):return None
    rows=complete_lines(exit_text.encode()).decode().splitlines()
    if [r for r in rows if r.startswith('battery-load-capture:')]!=['battery-load-capture: returned=yes clean=yes; physical accuracy NOT_TESTED']:return None
    try:return check_load_capture(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_app_files_result(exit_text):
    from serial_records import complete_lines
    from battery_desktop_smoke import check_files_capture
    if not battery_overlap_recipe(exit_text,'battery-app-files'):return None
    rows=complete_lines(exit_text.encode()).decode().splitlines()
    if [r for r in rows if r.startswith('battery-app-files-capture:')]!=['battery-app-files-capture: returned=yes clean=yes; physical accuracy NOT_TESTED']:return None
    try:return check_files_capture(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_home_desktop_result(exit_text):
    from battery_home_desktop_records import check_capture
    if not battery_overlap_recipe(exit_text,'battery-home-desktop'):return None
    try:return check_capture(exit_text.encode())
    except (AssertionError,ValueError):return None


def read_home_desktop_screenshots(workspace, text, count=1):
    """Read only the exact, bounded screenshot named by this completed session."""
    rows=re.findall(r'^deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/(Screen-[A-Za-z0-9-]+\.bmp)$',text,re.M)
    captures=re.findall(r'^deskd: screenshot captured path=/work/srvros-work/Screenshots/(Screen-[A-Za-z0-9-]+\.bmp) width=(\d+) height=(\d+)$',text,re.M)
    if len(rows)!=count or len(captures)!=count or len(set(rows))!=count or [r[0] for r in captures]!=rows:raise ValueError('Home desktop screenshot receipt missing or ambiguous')
    result=[]
    for name,(_,w,h) in zip(rows,captures):
        folder=workspace/'Screenshots';image=folder/name
        if folder.is_symlink() or image.is_symlink() or not image.is_file() or not 54<image.stat().st_size<=8*1024*1024+54:raise ValueError('Home desktop screenshot missing or unsafe')
        data=image.read_bytes();width,height=int(w),int(h)
        if len(data)!=54+width*height*4 or data[:2]!=b'BM' or struct.unpack_from('<I',data,2)[0]!=len(data) or struct.unpack_from('<IIiiHHI',data,10)!=(54,40,width,height,1,32,0):raise ValueError('Home desktop screenshot invalid')
        result.append((dict(name=name,width=width,height=height,sha256=hashlib.sha256(data).hexdigest()),data))
    return result


def verify_home_desktop_screenshot(workspace, text, saved, count=1):
    result=[]
    for info,data in read_home_desktop_screenshots(workspace,text,count):
        copy=saved/info['name'];copy.write_bytes(data)
        if copy.read_bytes()!=data:raise OSError('Home desktop screenshot copy verification failed')
        result.append(info)
    return result[0] if count==1 else result



def battery_home_work_result(exit_text):
    from battery_home_desktop_records import check_capture
    if not battery_overlap_recipe(exit_text,'battery-home-work'):return None
    try:return check_capture(exit_text.encode(),work=True)
    except (AssertionError,ValueError):return None


def battery_home_transitions_result(exit_text):
    from battery_home_desktop_records import check_capture
    if not battery_overlap_recipe(exit_text,'battery-home-transitions'):return None
    try:return check_capture(exit_text.encode(),transitions=True)
    except (AssertionError,ValueError):return None


def battery_home_session_result(exit_text):
    from battery_control_files_records import check_capture
    if not battery_overlap_recipe(exit_text,'battery-home-session'):return None
    try:return check_capture(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_home_result(exit_text):
    from battery_home_records import check_capture
    if not battery_overlap_recipe(exit_text,'battery-home'):return None
    try:return check_capture(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_smbus_files_result(exit_text):
    from battery_native_smbus_records import check_files
    if not battery_overlap_recipe(exit_text,'battery-smbus-files'):return None
    try:return check_files(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_smbus_transitions_result(exit_text):
    from battery_smbus_transition_records import check
    if not battery_overlap_recipe(exit_text,'battery-smbus-transitions'):return None
    try:return check(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_smbus_result(exit_text):
    from battery_native_smbus_records import check
    if not battery_overlap_recipe(exit_text,'battery-smbus'):return None
    try:return check(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_query_result(exit_text):
    from battery_native_query_records import check
    if not battery_overlap_recipe(exit_text,'battery-query'):return None
    try:return check(exit_text.encode())
    except (AssertionError,ValueError):return None


def battery_controls_result(exit_text):
    from serial_records import complete_lines
    from battery_controls_smoke import check
    if not battery_overlap_recipe(exit_text,'battery-controls'):return None
    rows=complete_lines(exit_text.encode()).decode().splitlines()
    if [r for r in rows if r.startswith('battery-controls-capture:')]!=['battery-controls-capture: returned=yes clean=yes; physical accuracy NOT_TESTED']:return None
    try:return check(exit_text.encode())
    except (AssertionError,ValueError):return None


def needs_attention(line):
    if line.startswith('intel-bootstrap-summary:'):
        from intel_gt_bootstrap import fields,SUMMARY
        try:
            s=fields(line,'intel-bootstrap-summary:',SUMMARY,('root',),(1,2,3,4,5,6,7,8))
            return not(s['complete']==1 and s['state']==2 and s['reason']==s['failed']==s['active']==0 and s['returned']==1)
        except ValueError:return True
    if line.startswith('intel-bootstrap-reset:'):
        from intel_gt_bootstrap import fields,RESET
        try:
            s=fields(line,'intel-bootstrap-reset:',RESET,('changed','restored'))
            return not(s['complete']==1 and s['stage']==9 and s['reason']==s['registered']==s['retained']==s['uncertain']==0)
        except ValueError:return True
    if line.startswith('intel-bootstrap-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-bootstrap-post-','intel-completion-',1))['complete']
        except ValueError:return True

    if line.startswith('intel-gpu-hold-summary:'):
        from intel_gpu_hold import gpu_hold_summary
        try:
            s=gpu_hold_summary(line)
            return not (s['complete']==s['restored']==s['returned']==1 and
                        s['state']==5 and s['phase']==2 and s['samples']==3 and
                        s['attempts']==s['writes']==s['issued']==s['admit_reads']==2 and
                        s['claim_borrows']==s['claim_returns']==1 and
                        not (s['reason'] or s['uncertain'] or s['borrow_active'] or s['borrow_fault']))
        except ValueError:return True
    if line.startswith('intel-reset-entry-summary:'):
        from intel_ring_transition import ring_summary
        try:return not ring_summary(line.replace('intel-reset-entry-','intel-ring-',1),entry=True)['complete']
        except ValueError:return True
    if line.startswith('intel-reset-entry-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-reset-entry-post-','intel-completion-',1))['complete']
        except ValueError:return True
    if line.startswith('intel-reset-admit:'):
        from intel_ring_reset import admit_summary
        try:return not admit_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-ring-entry-summary:'):
        from intel_ring_entry import entry_summary
        try:return not entry_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-ring-entry-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-ring-entry-post-','intel-completion-',1))['complete']
        except ValueError:return True

    if line.startswith('intel-ring-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-ring-post-','intel-completion-',1))['complete']
        except ValueError:return True
    if line.startswith('intel-ring-summary:'):
        from intel_ring_transition import ring_summary
        try:return not ring_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-memory-summary'):
        from intel_memory import summary
        try:return not summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-memory-case'):
        from intel_memory import case,case_complete
        try:return not case_complete(case(line))
        except ValueError:return True
    if line.startswith('intel-admission'):
        from intel_admission import admission_result
        try:
            result = admission_result(line)
            return result is None or result['summary']['code'] != 0
        except ValueError:
            return True
    if line.startswith('intel-compose-entry-summary:'):
        from intel_entry_admission import entry_summary
        try:return not entry_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-joint-summary:'):
        from intel_joint import fields,SUMMARY,authority
        try:
            s=fields(line,'intel-joint-summary',SUMMARY);authority(s)
            return not s['complete'] or bool(s['reason'] or s['retained'] or s['pinned'])
        except ValueError:return True
    if line.startswith('intel-claim-summary:'):
        from intel_joint import fields,CLAIM,authority
        try:
            s=fields(line,'intel-claim-summary',CLAIM);authority(s)
            return not s['complete'] or bool(s['reason'] or s['pinned'])
        except ValueError:return True
    if line.startswith('intel-claim-final-summary:'):
        from intel_held_interval import interval_summary
        try:return not interval_summary(line.replace('intel-claim-final-','intel-held-interval-',1))['complete']
        except ValueError:return True
    if line.startswith('intel-rehold-summary:'):

        from intel_engine_rehold import rehold_summary
        try:return not rehold_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-held-interval-summary:'):
        from intel_held_interval import interval_summary
        try:return not interval_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-held-reset-summary:'):
        from intel_engine_held_reset import reset_summary
        try:return not reset_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-held-requester-summary:'):
        from intel_held_requester import held_summary
        try:return not held_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-prepare-action:'):
        from intel_held_requester import action_summary
        try:return not action_summary(line)['completed']
        except ValueError:return True
    if line.startswith('intel-prepare-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-prepare-post-','intel-completion-',1))['complete']
        except ValueError:return True
    if line.startswith('intel-requester-summary:'):
        from intel_requester import requester_summary
        try:return not requester_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-prepare-summary:'):
        from intel_engine_prepare import prepare_summary
        try:return not prepare_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-takeover-summary:'):
        from intel_takeover import takeover_summary
        try:return not takeover_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-clock'):
        from intel_gt_wake import clock_row
        try:return bool(clock_row(line)['why'])
        except ValueError:return True
    if line.startswith('intel-bcs-clock:'):
        from intel_bcs_reset import core_clock_row
        try:return bool(core_clock_row(line,12 if line.split()[1]=='v=3' else 11 if line.split()[1]=='v=2' else 10)['why'])
        except ValueError:return True
    if line.startswith('intel-bcs-shutdown-summary:'):
        from intel_engine_census import _fields
        try:
            s=_fields(line,'intel-bcs-shutdown-summary:','v samples reads attempts writes reason begin end disabled entry_disabled uncertain owner_begin epoch'.split())
            return not(s['samples']==4 and s['reads']==32 and s['disabled']==s['entry_disabled']==1 and not any(s[k] for k in ('attempts','writes','reason','uncertain')) and 0<s['owner_begin']<s['begin']<s['end']<=s['begin']+100000 and s['epoch']<1<<32)
        except ValueError:return True
    if line.startswith('intel-bcs-summary:'):
        from intel_bcs_reset import summary
        try:return not summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-bcs-post-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line.replace('intel-bcs-post-','intel-completion-',1))['complete']
        except ValueError:return True
    if line.startswith('intel-reset-ready-summary:'):

        from intel_reset_ready import summary
        try:return not summary(line)['complete']
        except ValueError:return True

    if line.startswith('intel-completion-summary:'):
        from intel_completion_audit import summary
        try:return not summary(line)['complete']
        except ValueError:return True

    if line.startswith('intel-pinned-summary:'):
        from intel_pinned_readers import summary
        try:return not summary(line)['complete']
        except ValueError:return True

    if line.startswith('intel-hda-lease-phase:'):
        from intel_hda_lease import phase_needs_attention
        return phase_needs_attention(line)
    if line.startswith('intel-hda-lease-summary:'):
        from intel_hda_lease import lease_summary
        try:return not lease_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-hda-owner-phase:'):
        from intel_hda_owner import phase_needs_attention
        return phase_needs_attention(line)
    if line.startswith('intel-hda-owner-summary:'):
        from intel_hda_owner import owner_summary
        try:return not owner_summary(line)['complete']
        except ValueError:return True
    if line.startswith('intel-hda-summary:'):
        from intel_display_hda import summary_result
        try:
            return not summary_result(line)['complete']
        except ValueError:
            return True
    if line.startswith(('intel-hda-bcs-summary:','intel-ring-owner:','intel-ring-entry-owner:')):
        from intel_joint import fields,SUMMARY,authority
        try:
            s=fields(line.replace(line.split(':',1)[0]+':','intel-joint-summary:',1),'intel-joint-summary',SUMMARY);authority(s)
            return bool(s['state']!=4 or s['reason'] or s['pinned'] or s['retained'] or not s['hda_complete'] or s['complete'] or s['gpu_complete'] or s['attached'])
        except ValueError:return True
    if line.startswith('intel-shutdown-summary:'):
        from intel_shutdown import FIELDS
        from intel_engine_census import _fields
        try:
            s=_fields(line,'intel-shutdown-summary:',FIELDS)
            return not s['complete'] or any(s[k]!=1 for k in ('borrowed','returned','blocked','stable')) or s['reset_writes']!=0 or s['managed_pages']!=0
        except ValueError:return True
    if line.startswith('intel-blitter-summary:'):
        from intel_blitter import blitter_summary_complete
        try:
            return not blitter_summary_complete(line)
        except ValueError:
            return True
    # Successful wake receipts carry reason=0. Decode the entire receipt;
    # malformed, refused and retained leases must still attract attention.
    if line.startswith('intel-wake-summary:'):
        from intel_gt_wake import wake_result
        try:
            result = wake_result(line,summary_only=True)
            return not result or not result['summary_complete']
        except ValueError:
            return True
    # App tracing emits accounting on normal admission/retirement. Match the
    # entire schema. scheduler.c trace_ready records the longest ready wait:
    # 0 preemption, 1 signal, 2 deadline. Wakeups require a preceding block.
    if line.startswith("app-phase-sched: ") and "reason=" in line:
        phase = re.fullmatch(
            r"app-phase-sched: pid=\d+ role=\d+ window=\d+ stage=[a-z0-9-]+ "
            r"start_us=([0-9]{1,20}) end_us=([0-9]{1,20}) blocked_us=\d+ ready_us=\d+ "
            r"blocks=([0-9]{1,20}) dispatches=([0-9]{1,20}) exclusions=0 invalid=0 max_ready_us=\d+ reason=([012])",
            line)
        return (phase is None or int(phase[2]) < int(phase[1]) or
                (phase[5] != "0" and (not int(phase[3]) or not int(phase[4]))))
    if re.fullmatch(r"deskd: resources reason=(?:opened|retired) clients=\d+ children=\d+ clipboard_peers=\d+ window_capacity=\d+ cache_bytes=\d+ cache_budget=\d+ gui_queue_budget=\d+ gui_queue_depth=\d+ gui_surface_record_budget=\d+ gui_surface_pixel_budget=\d+", line):
        return False
    if line.startswith(("desktop-capacity: result=FAIL", "document-capacity: result=FAIL", "chooser-capture: FAIL")):
        return True
    # Moving contacts must not become taps. This exact cumulative counter is
    # expected during pointer work; other reason/failure lines remain actionable.
    if re.fullmatch(r"trackpad-tap-reject: reason=movement count=[0-9]{1,10} two_finger=[0-9]{1,10} max_age_us=[0-9]{1,10} max_travel=[0-9]{1,10}",line):
        return False
    # No peer departure or conflicting station report during WPA2.
    if re.fullmatch(
            r"air-bcm4360: station_ie=22 default_ie=0 raw_m1=1 raw_m3=1 sta_m3=1 "
            r"conflict=0 peer_exit=0x0000000000000000 reason=0", line):
        return False
    # A verified local disassociation has an 802.11 reason code.
    leave = re.fullmatch(
        r"air-bcm4360: link_leave_reason=(0|3|8) peer_mask=(0|3) drain_polls=([0-9]{1,3}) "
        r"released=([01]) listen_polls=([0-9]{1,4}) m1=([01])", line)
    if leave:
        reason, peers, polls, released, listen, _ = map(int, leave.groups())
        if listen > 1000 or polls > 200:
            return True
        if reason == 0:
            return bool(peers or polls or released)
        return peers != 3 or released != 1
    if any(token in line for token in ("SAVE FAILED","deskd: FAIL","reason=","exception:")):
        return True
    if line.startswith(("laptop-capture: completed=NO", "battery: HALTED", "battery: FAILED", "battery: REFUSED", "battery-capture: returned=yes clean=NO",
                        "battery-transition: INCOMPLETE", "battery-transition-capture: returned=yes clean=NO",
                        "battery-query-capture: returned=yes clean=NO", "battery-native-query: REFUSED", "battery-controls-capture: returned=yes clean=NO", "battery-controls: FAIL", "battery-ui: FAIL", "desktop-controls: completed=NO", "battery-app-files-capture: returned=yes clean=NO", "battery-app-files: FAIL", "battery-load-capture: returned=yes clean=NO", "battery-text-load: FAIL", "battery-text-capture: returned=yes clean=NO", "battery-desktop: FAIL", "desktop-coexist: completed=NO", "battery-desktop-capture: returned=yes clean=NO",
                        "battery-service-test: FAIL", "battery-service-capture: returned=yes clean=NO",
                        "workspace-image: revoked clean=NO", "workspace-image: preparation FAILED")):return True
    if line.startswith("deskd: brightness requested=") and "result=-1" in line:
        return True
    if re.match(r"(?:audio|smc): state=4(?: |$)",line):
        return True
    parsed=device_snapshot(line)
    if not parsed:return False
    kind,fields=parsed
    if kind=="pcm":return fields["pcm_state"]==6 or fields.get("underruns",0)>0
    if kind=="power":return fields.get("rejected",0)>0 or (fields.get("flags",0)&4)!=0
    return (kind in ("audio","smc") and fields[kind+"_state"]==4) or (kind=="thermal" and fields.get("flags",0)&8)!=0


def battery_preflight_result(text, *, air71=False):
    model = "MacBookAir7,1" if air71 else "MacBookAir6,1"
    if text.count("battery-preflight: model=")!=1:
        return None
    header=re.findall(rf"^battery-preflight: model={model} pm1_control=(0x[0-9a-f]+) pm1_status=(0x[0-9a-f]+) pm1_enable=(0x[0-9a-f]+) ec_status=(0x[0-9a-f]+) SCI=9 EC_GPE=0x4e$",text,re.M)
    rows=re.findall(r"^battery-preflight: gpe_byte=(\d+) status=(0x[0-9a-f]+) enable=(0x[0-9a-f]+)$",text,re.M)
    if len(header)!=1 or len(rows)!=16 or [int(r[0]) for r in rows]!=list(range(16)):
        return None
    if 'battery-preflight: complete reads=36 writes=0; no EC data/commands, AML, ACPI mode, SCI ownership or battery samples' not in text or 'battery-preflight: REFUSED' in text:
        return None
    values=[int(v,16) for v in header[0]]
    if any(v>65535 for v in values[:3]) or values[3]>255 or any(int(v,16)>255 for row in rows for v in row[1:]):return None
    return dict(zip(('pm1_control','pm1_status','pm1_enable','ec_status'),values),gpe=[{'byte':int(i),'status':int(st,16),'enable':int(en,16)} for i,st,en in rows],hardware_acceptance='pending',battery_samples=False)


def session_log_limit(exit_preview):
    # A larger read bound is not acceptance. Preserve old 64 KiB sessions while
    # allowing historical v38 sessions alongside later ordinary desktop runs;
    # the strict receipt/recipe readers below still decide their actual scope.
    lines=exit_preview.splitlines()
    provider=any(l.startswith(b'intel-vtd-drain: v=6 b=') for l in lines) and any(
        l.startswith(b'intel-command-ownership: v=1 b=') for l in lines)
    bootstrap_versions = tuple(f'intel-bootstrap-summary: v={version} '.encode() for version in range(1, 13))
    bootstrap = any(line.startswith(b'intel-wake-summary: v=37 ') for line in lines) and any(
        line.startswith(bootstrap_versions) for line in lines)
    return 98304 if provider or bootstrap else 65536


def collect(mount, volume, output, *, radio_capture=None, cal5_cleanup_capture=False, http5_capture=False, reconnect5_capture=False, http_reconnect5_capture=False):
    # Only one caller-identified session/release may use the fixed larger bound.
    # This transports evidence; it does not establish hardware acceptance.
    if not isinstance(cal5_cleanup_capture,bool) or (cal5_cleanup_capture and radio_capture is None):
        raise ValueError("Calibration cleanup capture requires explicit radio session/release")
    if not isinstance(http5_capture,bool) or (http5_capture and (radio_capture is None or not cal5_cleanup_capture)):
        raise ValueError("HTTP capture requires explicit radio identity and calibration4MiB profile")
    if not isinstance(reconnect5_capture,bool) or (reconnect5_capture and
            (radio_capture is None or not cal5_cleanup_capture or http5_capture)):
        raise ValueError("Reconnect capture requires its own explicit radio identity and calibration4MiB profile without HTTP")
    if not isinstance(http_reconnect5_capture,bool) or (http_reconnect5_capture and
            (radio_capture is None or not cal5_cleanup_capture or http5_capture or reconnect5_capture)):
        raise ValueError("HTTP reconnect capture requires its own explicit identity and calibration4MiB profile")
    if radio_capture is not None:
        if (not isinstance(radio_capture,tuple) or len(radio_capture)!=2 or
                not all(isinstance(v,str) for v in radio_capture) or
                not SESSION.fullmatch(radio_capture[0]) or not re.fullmatch(r"[0-9a-f]{16}",radio_capture[1])):
            raise ValueError("Invalid explicit radio capture identity")
    workspace = mount / "srvros-work"
    marker = workspace / ".workspace"
    if workspace.is_symlink() or marker.is_symlink() or not marker.is_file():
        raise ValueError("Prepared workspace missing or unsafe")
    expected = f"SRVROS-WORKSPACE-V1 {volume}\n".encode()
    if marker.stat().st_size != len(expected) or marker.read_bytes() != expected:
        raise ValueError("Workspace marker does not match the USB volume")
    logs = workspace / "Logs"
    if logs.is_symlink() or not logs.is_dir():
        raise ValueError("No desktop session logs on this volume yet")
    sessions = sorted(p for p in logs.iterdir() if SESSION.fullmatch(p.name))
    if not sessions or len(sessions) > 4096:
        raise ValueError("No sessions found, or session count exceeds collection limit")
    if http5_capture and sum(p.name==radio_capture[0] for p in sessions)!=1:
        raise ValueError("Missing selected HTTP session")
    if (reconnect5_capture or http_reconnect5_capture) and sum(p.name==radio_capture[0] for p in sessions)!=1:
        raise ValueError("Missing selected reconnect session")
    # Validate and read everything before creating the local collection.
    snapshots = []
    total_bytes = 0
    for folder in sessions:
        if folder.is_symlink() or not folder.is_dir():
            raise ValueError(f"Unsafe session path: {folder.name}")
        payload = {}
        for name in (*FILES, "ecam.log", "window.log", "stolen-progress.log", "park-timing.log", *(f"checkpoint-{i:02x}.log" for i in range(32))):
            source = folder / name
            if source.is_symlink():
                raise ValueError(f"Unsafe log path: {folder.name}/{name}")
            if not source.exists():
                continue
            extended=radio_capture is not None and folder.name==radio_capture[0] and name in FILES
            limit=(CAL5_LOG_BYTES if cal5_cleanup_capture else RADIO_LOG_BYTES) if extended else MAX_LOG_BYTES
            if not source.is_file() or source.stat().st_size > limit:
                raise ValueError(f"Invalid log: {folder.name}/{name}")
            total_bytes += source.stat().st_size
            if total_bytes > 64*1024*1024:
                raise ValueError("Collection exceeds 64 MiB; archive older session folders first")
            payload[name] = source.read_bytes()
            if len(payload[name]) > limit:
                raise ValueError("Log changed while reading")
            if http5_capture and extended:
                from wifi_http5_log import boot_identity as http5_identity
                http5_identity(payload[name].decode("utf-8",errors="strict"),radio_capture[1],volume)
            if reconnect5_capture and extended:
                from wifi_reconnect5_log import boot_identity as reconnect5_identity
                reconnect5_identity(payload[name].decode("utf-8",errors="strict"),radio_capture[1],volume)
            if http_reconnect5_capture and extended:
                from wifi_http_reconnect5_log import boot_identity as http_reconnect5_identity
                http_reconnect5_identity(payload[name].decode("utf-8",errors="strict"),radio_capture[1],volume)
            if len(payload[name])>MAX_LOG_BYTES:
                text=payload[name].decode("utf-8",errors="strict")
                check_large_radio_identity(text, radio_capture[1], cal5_cleanup_capture)
        if http5_capture and folder.name==radio_capture[0] and not any(name in payload for name in FILES):
            raise ValueError("Selected HTTP session has no boot/exit identity snapshot")
        if (reconnect5_capture or http_reconnect5_capture) and folder.name==radio_capture[0] and not {"boot.log","exit.log"}<=set(payload):
            raise ValueError("Selected reconnect session requires both boot and exit identity snapshots")
        # Recognizable Intel ownership logs retain their own historical
        # budgets. Other profiles can legitimately capture up to 1 MiB.
        # Check the collected bytes, not a second read of a mutable path.
        exit_log=payload.get("exit.log",b"")
        if any(line.startswith((b"intel-vtd-drain:",b"intel-command-ownership:",
                                b"intel-bootstrap-summary:")) for line in exit_log.splitlines()):
            budget=session_log_limit(exit_log)
            for name,data in payload.items():
                if len(data)>budget:
                    raise ValueError(f"Invalid Intel log: {folder.name}/{name}")
        snapshots.append((folder.name, payload))
    output.mkdir(parents=True, exist_ok=True)
    destination = Path(tempfile.mkdtemp(prefix="collection-", dir=output))
    records = []
    for name, payload in snapshots:
        saved = destination / name
        saved.mkdir()
        for filename, data in payload.items():
            (saved / filename).write_bytes(data)
            if (saved / filename).read_bytes() != data:
                raise OSError("Local collection verification failed")
        # Compact park receipts duplicate a subset of exit.log. Preserve their
        # bytes without passing duplicate records to full-session decoders.
        park_timing=payload.get('park-timing.log')
        raw_payload={name:data for name,data in payload.items() if name!='park-timing.log'}
        payload=raw_payload
        bootstrap_profile=any(line.startswith(b'laptop-capture: boot options=') and any(t in line.split() for t in (b'srvros.intel-ring=gt-bootstrap-v1',b'srvros.intel-ring=gt-bootstrap-seconds-v1',b'srvros.intel-ring=gt-bootstrap-practical-v1',b'srvros.intel-ring=gt-bootstrap-range-v1',b'srvros.intel-ring=gt-bootstrap-primary-v1',b'srvros.intel-ring=gt-bootstrap-aux-v1',b'srvros.intel-ring=gt-bootstrap-flush-v1',b'srvros.intel-ring=gt-bootstrap-memory-v1',b'srvros.intel-ring=gt-bootstrap-arena-v1',b'srvros.intel-ring=gt-bootstrap-context-v1')) for data in raw_payload.values() for line in data.splitlines())
        vtd_profile=any(b'srvros.intel-ring=vtd-drain-v1' in data for data in raw_payload.values())
        source_audit_profile=vtd_profile or any(b'srvros.intel-ring=source-audit-v1' in data for data in raw_payload.values())
        source_engines_profile=any(b'srvros.intel-ring=source-engines-v1' in data for data in raw_payload.values())
        source_requester_profile=any(b'srvros.intel-ring=source-requester-v1' in data for data in raw_payload.values())
        startup_transfer_profile=any(b'srvros.intel-ring=startup-transfer-v1' in data for data in raw_payload.values())
        startup_buffers_profile=any(b'srvros.intel-ring=startup-buffers-v1' in data for data in raw_payload.values())
        buffers_decode_error=None
        if bootstrap_profile or source_audit_profile or source_engines_profile or source_requester_profile or startup_buffers_profile or startup_transfer_profile:
            from intel_startup_buffers import buffers_view
            from intel_startup_transfer import shared_view
            from intel_source_requester import shared_view as requester_shared_view
            from intel_source_engines import shared_view as engines_shared_view
            from intel_source_audit import shared_view as audit_shared_view
            from intel_vtd_native import drain_shared_view
            from intel_gt_bootstrap import historical_view as bootstrap_view
            def selected_bootstrap_view(data):
                words=next((l.split('=',1)[1].split() for l in data.splitlines() if l.startswith('laptop-capture: boot options=')),[])
                context='srvros.intel-ring=gt-bootstrap-context-v1' in words
                arena=context or 'srvros.intel-ring=gt-bootstrap-arena-v1' in words
                flush='srvros.intel-ring=gt-bootstrap-flush-v1' in words
                aux=flush or 'srvros.intel-ring=gt-bootstrap-aux-v1' in words
                primary=aux or 'srvros.intel-ring=gt-bootstrap-primary-v1' in words
                range_check=primary or 'srvros.intel-ring=gt-bootstrap-range-v1' in words
                memory=range_check or arena or 'srvros.intel-ring=gt-bootstrap-memory-v1' in words
                return bootstrap_view(data,seconds='srvros.intel-ring=gt-bootstrap-seconds-v1' in words,practical=memory or 'srvros.intel-ring=gt-bootstrap-practical-v1' in words,memory=memory,arena=arena,context=context,range_check=range_check,primary=primary,aux=aux,flush=flush)
            decode=selected_bootstrap_view if bootstrap_profile else drain_shared_view if vtd_profile else audit_shared_view if source_audit_profile else engines_shared_view if source_engines_profile else requester_shared_view if source_requester_profile else shared_view if startup_transfer_profile else buffers_view
            try:
                # Only the checked v31 dispatch may normalize shared wire schemas.
                # Saved files above remain exact raw bytes; never publish a v30 result.
                payload={name:decode(data.decode('utf-8',errors='replace')).encode() for name,data in raw_payload.items()}
            except ValueError as error:
                buffers_decode_error=str(error)
                payload=raw_payload
        text = "\n".join(data.decode("utf-8", errors="replace") for data in payload.values())
        releases = session_releases(text)
        attention = sorted(set(line for line in text.splitlines() if needs_attention(line)))
        if "exit.log" not in payload:
            attention.append("collection: missing exit snapshot; session incomplete")
        if len(releases) > 1:
            attention.append("collection: conflicting boot release identities")
        intel_gt_bootstrap=None
        if bootstrap_profile:
            from intel_gt_bootstrap import bootstrap_result,verify_bootstrap_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_gt_bootstrap=bootstrap_result(final,native=True)
                verify_bootstrap_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_gt_bootstrap or not (intel_gt_bootstrap['native_complete'] or intel_gt_bootstrap.get('diagnostic_complete')):attention.append('Intel full-GT bootstrap incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel full-GT bootstrap: '+str(error))
        intel_vtd_drain=None
        intel_source_audit=None
        if vtd_profile:
            from intel_vtd_native import drain_result,verify_drain_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                vtd_proof=drain_result(final,native=True)
                verify_drain_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                intel_vtd_drain=vtd_proof
                intel_source_audit=intel_vtd_drain['audit']
                if not intel_vtd_drain['native_complete']:attention.append('Intel disabled-state VT-d drain incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel disabled-state VT-d drain: '+str(error))
        def read_shared(reader, *args, **kwargs):
            # Only the strict raw policy/checkpoint receiver above can select
            # a VT-d policy. A profile token alone grants no relaxed projection.
            if not vtd_profile:
                return reader(*args, **kwargs)
            if intel_vtd_drain is None:
                raise ValueError('VT-d raw receipt/checkpoint policy not validated')
            from intel_timing_policy import preparation_policy
            with preparation_policy(intel_vtd_drain['prepare_budget_us']):
                return reader(*args, **kwargs)

        write_proof=battery_usb_write_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if write_proof:
            try:
                data=verify_battery_scratch(workspace,write_proof)
                scratch_copy=saved/"battery-scratch.bin"
                scratch_copy.write_bytes(data)
                if scratch_copy.read_bytes()!=data:raise OSError("Scratch copy verification failed")
                write_proof['payload_verified']=True
                write_proof['payload_sha256']=hashlib.sha256(data).hexdigest()
            except (OSError,ValueError) as error:
                attention.append("collection: "+str(error))
                write_proof=None
        image_proof=battery_filesystem_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-filesystem' in text and image_proof is None:
            attention.append('collection: isolated filesystem completion missing or invalid')
        if image_proof:
            try:
                image_proof['image_sha256']=verify_battery_image(workspace,image_proof,saved)
                image_proof['image_verified']=True
            except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
                attention.append("collection: "+str(error));image_proof=None
        home_work_proof=battery_home_work_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-home-work(?:\s|$)',text) and home_work_proof is None:
            attention.append('collection: attended Home work missing, invalid or incomplete')
        if home_work_proof:
            try:
                if set(payload)!=set(FILES):raise ValueError('Home work periodic logs missing')
                home_work_proof['screenshot']=verify_home_desktop_screenshot(workspace,payload['exit.log'].decode('utf-8',errors='replace'),saved)
            except (OSError,ValueError) as error:
                attention.append('collection: '+str(error));home_work_proof=None
        home_transitions_proof=battery_home_transitions_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-home-transitions(?:\s|$)',text) and home_transitions_proof is None:
            attention.append('collection: guided Home AC transitions missing, invalid or incomplete')
        if home_transitions_proof:
            try:
                if set(payload)!=set(FILES):raise ValueError('Home transition periodic logs missing')
                home_transitions_proof['screenshots']=verify_home_desktop_screenshot(workspace,payload['exit.log'].decode('utf-8',errors='replace'),saved,3)
            except (OSError,ValueError) as error:
                attention.append('collection: '+str(error));home_transitions_proof=None
        home_desktop_proof=battery_home_desktop_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-home-desktop(?:\s|$)',text) and home_desktop_proof is None:
            attention.append('collection: continuous Home desktop completion missing, invalid or refused')
        if home_desktop_proof:
            try:
                if set(payload)!=set(FILES):raise ValueError('Home desktop periodic logs missing')
                home_desktop_proof['screenshot']=verify_home_desktop_screenshot(workspace,payload['exit.log'].decode('utf-8',errors='replace'),saved)
            except (OSError,ValueError) as error:
                attention.append('collection: '+str(error));home_desktop_proof=None
        home_session_proof=battery_home_session_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-home-session(?:\s|$)',text) and home_session_proof is None:
            attention.append('collection: Home desktop-session completion missing, invalid or refused')
        if home_session_proof:
            try:
                study=mount/'battery-study'
                if study.is_symlink() or not study.is_dir():raise ValueError('Home session study directory missing or unsafe')
                expected={'anchor.txt',*(f'text-{i}.txt' for i in range(1,6))}
                if {p.name for p in study.iterdir()}!=expected:raise ValueError('Home session file set differs')
                for filename in expected:
                    p=study/filename;want=b'Untouched ordinary workspace data\n' if filename=='anchor.txt' else b'AA'
                    if p.is_symlink() or not p.is_file() or p.stat().st_size!=len(want) or p.read_bytes()!=want:raise ValueError('Home session file content differs: '+filename)
                    target=saved/'battery-home-session';target.mkdir(exist_ok=True)
                    (target/filename).write_bytes(want)
                    if (target/filename).read_bytes()!=want:raise OSError('Home session backup verification failed')
                home_session_proof['files_verified']=True
            except (OSError,ValueError) as error:
                attention.append('collection: '+str(error));home_session_proof=None
        home_proof=battery_home_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-home(?:\s|$)',text) and home_proof is None:
            attention.append('collection: mounted Home battery completion missing, invalid or refused')
        smbus_files_proof=battery_smbus_files_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-smbus-files' in text and smbus_files_proof is None:
            attention.append('collection: SMBus Text/file completion missing or invalid')
        if smbus_files_proof:
            try:
                from battery_desktop_smoke import verify_app_image
                smbus_files_proof['image_sha256']=verify_battery_image(workspace,smbus_files_proof,saved,verify_app_image)
                smbus_files_proof['image_verified']=True
            except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
                attention.append("collection: "+str(error));smbus_files_proof=None
        smbus_transitions_proof=battery_smbus_transitions_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-smbus-transitions' in text and smbus_transitions_proof is None:
            attention.append('collection: parked AC transitions missing, invalid or incomplete')
        smbus_proof=battery_smbus_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=battery-smbus(?:\s|$)',text) and smbus_proof is None:
            attention.append('collection: native SMBus completion missing, invalid or not exercised')
        query_proof=battery_query_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-query' in text and query_proof is None:
            attention.append('collection: native query return missing, invalid or not exercised')
        controls_proof=battery_controls_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-controls' in text and controls_proof is None:
            attention.append('collection: battery controls completion missing or invalid')
        app_files_proof=battery_app_files_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-app-files' in text and app_files_proof is None:
            attention.append('collection: battery application-file completion missing or invalid')
        if app_files_proof:
            try:
                from battery_desktop_smoke import verify_app_image
                app_files_proof['image_sha256']=verify_battery_image(workspace,app_files_proof,saved,verify_app_image)
                app_files_proof['image_verified']=True
            except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
                attention.append("collection: "+str(error));app_files_proof=None
        load_proof=battery_load_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-load' in text and load_proof is None:
            attention.append('collection: Text/filesystem overlap completion missing or invalid')
        if load_proof:
            try:
                load_proof['image_sha256']=verify_battery_image(workspace,load_proof['filesystem'],saved)
                load_proof['image_verified']=True
            except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
                attention.append("collection: "+str(error));load_proof=None
        desktop_proof=battery_desktop_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        text_proof=battery_text_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if 'srvros.capture=battery-text' in text and text_proof is None:
            attention.append('collection: battery Text overlap completion missing or invalid')
        if 'srvros.capture=battery-desktop' in text and desktop_proof is None:
            attention.append('collection: battery desktop overlap completion missing or invalid')
        air71_preflight = 'srvros.battery-preflight=air71' in text
        preflight=battery_preflight_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"), air71=air71_preflight)
        if (air71_preflight or 'srvros.battery-preflight=air61' in text) and preflight is None:
            attention.append('collection: passive battery preflight missing, refused or incomplete')
        from posix_capture_result import capture_result as posix_result
        posix_proof=posix_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if re.search(r'srvros\.capture=posix(?:\s|$)',text) and posix_proof is None:
            attention.append('collection: POSIX capture missing, failed or incomplete')
        from intel_display_capture import capture_result as intel_display_result
        intel_display=None
        if re.search(r'srvros\.capture=intel-display(?:\s|$)',text):
            try:
                intel_display=intel_display_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if (not intel_display or not intel_display['observation_complete']) and 'srvros.intel-lifetime=fixture' not in text and 'srvros.intel-memory=fixture' not in text:
                    attention.append('collection: Intel display observation refused, failed or incomplete')
            except ValueError as error:
                attention.append('collection: invalid Intel display observation: '+str(error))
        intel_backing=None
        if 'srvros.intel-backing=read-only' in text:
            from intel_display_backing import backing_result
            try:
                intel_backing=backing_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_backing or not intel_backing['observation_complete']:
                    attention.append('collection: Intel backing observation refused, failed or incomplete')
            except ValueError as error:
                attention.append('collection: invalid Intel backing observation: '+str(error))
        intel_wake=None
        if 'srvros.intel-wake=trial' in text:
            try:
                from intel_gt_wake import native_wake_result,verify_wake_checkpoint
                intel_wake=read_shared(native_wake_result,payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_wake or not intel_wake['native_wake_complete']:attention.append("Intel cooperative wake lease incomplete or refused")
                else:
                    pre=payload.get("session-a.log",b"").decode("utf-8",errors="replace")
                    read_shared(verify_wake_checkpoint,pre,payload.get("exit.log",b"").decode("utf-8",errors="replace"),native=True)
            except ValueError as error:attention.append("Invalid Intel wake receipt: "+str(error))
        intel_gpu_hold=None
        if 'srvros.intel-gpu-requester=hold' in text and 'srvros.intel-ring=reset-v1' not in text:
            try:
                from intel_gpu_hold import native_gpu_hold_result,verify_gpu_hold_checkpoint
                intel_gpu_hold=native_gpu_hold_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not intel_gpu_hold or not intel_gpu_hold['native_complete']:attention.append('Intel GPU requester hold incomplete or refused')
                else:verify_gpu_hold_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True)
            except ValueError as error:attention.append('Invalid Intel GPU requester hold receipt: '+str(error))
        intel_joint=None
        if 'srvros.intel-joint=hda-claim' in text:
            try:
                from intel_joint import native_joint_result,verify_joint_checkpoint
                j=native_joint_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'));intel_joint=j
                if not j or not j['native_complete']:attention.append('Intel joint HDA/GPU lifetime incomplete or refused')
                else:verify_joint_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True)
            except ValueError as error:attention.append('Invalid Intel joint HDA/GPU receipt: '+str(error))
        if 'srvros.intel-rehold=request-cancel' in text:
            try:
                from intel_engine_rehold import native_rehold_result,verify_rehold_checkpoint
                held=native_rehold_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not held or not held['native_complete']:attention.append('Intel post-reset rehold incomplete or refused')
                else:verify_rehold_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True)
            except ValueError as error:attention.append('Invalid Intel post-reset rehold: '+str(error))
        if 'srvros.intel-interval=read-only' in text:
            try:
                from intel_held_interval import native_held_interval_result,verify_interval_checkpoint
                interval=native_held_interval_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not interval or not interval['native_complete']:attention.append('Intel held interval incomplete or refused')
                else:verify_interval_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True)
            except ValueError as error:attention.append('Invalid Intel held interval: '+str(error))
        if 'srvros.intel-bcs-reset=held-blitter-only' in text:
            try:
                from intel_engine_held_reset import native_held_reset_result
                reset=native_held_reset_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not reset or not reset['native_complete']:attention.append('Intel held BCS reset incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel held BCS reset: '+str(error))
        elif 'srvros.intel-held-requester=read-only' in text:
            try:
                from intel_held_requester import native_held_result
                held=native_held_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not held or not held['native_complete']:attention.append('Intel held requester capture incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel held requester capture: '+str(error))
        if 'srvros.intel-requester=read-only' in text:
            try:
                from intel_requester import native_requester_result
                req=native_requester_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not req or not req['native_complete']:attention.append("Intel PCI requester capture incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel PCI requester capture: "+str(error))
        if 'srvros.intel-engines-prepare=request-cancel' in text:
            try:
                from intel_engine_prepare import native_prepare_result
                prepared=native_prepare_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not prepared or not prepared['native_complete']:attention.append("Intel engine preparation incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel engine preparation: "+str(error))
        if 'srvros.intel-takeover=preflight' in text:
            try:
                from intel_takeover import native_takeover_result
                take=native_takeover_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not take or not take['native_observation_complete']:attention.append("Intel cold-takeover preflight incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel cold-takeover preflight: "+str(error))
        intel_firmware=None
        if 'srvros.intel-firmware=read-only' in text:
            try:
                from intel_gt_firmware import native_firmware_result
                intel_firmware=native_firmware_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_firmware or not intel_firmware['native_observation_complete']:attention.append("Intel firmware census incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel firmware census receipt: "+str(error))
        intel_gt=None
        if 'srvros.intel-gt-preflight=read-only' in text:
            try:
                from intel_gt_preflight import native_gt_result
                intel_gt=native_gt_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_gt or not intel_gt['native_observation_complete']:attention.append("Intel GT preflight incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel GT preflight receipt: "+str(error))
        intel_handoff=None
        if 'srvros.intel-handoff=qualify' in text:
            try:
                from intel_handoff import native_handoff_result
                intel_handoff=native_handoff_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_handoff or not intel_handoff['native_qualification_complete']:attention.append("Intel handoff qualification incomplete or refused")
            except ValueError as error:attention.append("Invalid Intel handoff receipt: "+str(error))
        intel_window=None
        if 'srvros.intel-window=read-only' in text:
            try:
                from intel_ggtt_window import native_window_result
                intel_window=native_window_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_window or not intel_window['native_observation_complete']: attention.append("Intel GGTT window observation incomplete or refused")
            except ValueError as error: attention.append("Invalid Intel GGTT window receipt: "+str(error))
        intel_cache=None
        if 'srvros.intel-cache=read-only' in text:
            try:
                from intel_cache import native_cache_result
                intel_cache=native_cache_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_cache or not intel_cache['native_observation_complete']: attention.append("Intel cache observation incomplete or refused")
            except ValueError as error: attention.append("Invalid Intel cache receipt: "+str(error))
        intel_dma=None
        if 'srvros.intel-dma=read-only' in text:
            try:
                from intel_dma_observe import dma_result
                intel_dma=dma_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                if not intel_dma or not intel_dma['observation_complete']: attention.append("Intel DMA observation incomplete or refused")
            except ValueError as error: attention.append("Invalid Intel DMA receipt: "+str(error))
        intel_memory=None
        if 'srvros.intel-memory=' in text:
            from intel_memory import memory_result,verify_memory_checkpoint
            try:
                intel_memory=memory_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                expected='fixture' if 'srvros.intel-memory=fixture' in text else 'native'
                if not intel_memory or not intel_memory['complete'] or intel_memory['kind']!=expected:
                    attention.append('collection: private backing ownership refused, failed, mismatched or incomplete')
                verify_memory_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=expected=='native')
            except ValueError as error:
                attention.append('collection: invalid private backing ownership: '+str(error))
        intel_lifetime=None
        if 'srvros.intel-lifetime=' in text:
            from intel_scanout_lifetime import lifetime_result
            try:
                intel_lifetime=lifetime_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
                expected='fixture' if 'srvros.intel-lifetime=fixture' in text else 'native'
                if not intel_lifetime or not intel_lifetime['complete'] or intel_lifetime['kind']!=expected:
                    attention.append('collection: shadow scanout lifecycle refused, failed, mismatched or incomplete')
            except ValueError as error:
                attention.append('collection: invalid shadow scanout lifecycle: '+str(error))
        from storage_wait_result import capture_result,PAYLOAD
        storage_wait=capture_result(payload.get("exit.log",b"").decode("utf-8",errors="replace"))
        if storage_wait:
            fixture=logs/name/'wait-fixture.bin'
            if (storage_wait['path']!=f'/work/srvros-work/Logs/{name}/wait-fixture.bin' or
                fixture.is_symlink() or not fixture.is_file() or fixture.stat().st_size!=len(PAYLOAD) or
                fixture.read_bytes()!=PAYLOAD):
                attention.append('collection: storage wait fixture missing, unsafe or mismatched');storage_wait=None
            else:
                (saved/'wait-fixture.bin').write_bytes(PAYLOAD)
                if (saved/'wait-fixture.bin').read_bytes()!=PAYLOAD:raise OSError('Storage wait fixture copy mismatch')
                storage_wait['payload_verified']=True
        if 'srvros.capture=storage-wait' in text and storage_wait is None:
            attention.append('collection: storage wait comparison missing or invalid')
        ecam_proof=None
        if 'srvros.ecam=air61-2m-test' in text or 'ecam.log' in payload:
            from hardware_haswell_ecam import ecam_result
            ecam_proof=ecam_result(payload.get('ecam.log',b'').decode('utf-8',errors='replace'),
                                   payload.get('exit.log',b'').decode('utf-8',errors='replace'),name)
            if not ecam_proof or not ecam_proof['source_completed']:
                attention.append('collection: boot ECAM and alias dual-file proof missing, refused or incomplete')
        intel_engines=None
        if 'srvros.intel-engines=read-only' in text and 'srvros.intel-completion=read-only' not in text:
            from intel_engine_census import engine_result
            try:
                intel_engines=engine_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not intel_engines or not intel_engines['observation_complete'] or not intel_wake or not intel_wake['native_wake_complete']:attention.append('Intel engine census incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel engine census: '+str(error))
        if 'srvros.intel-completion=read-only' in text:
            from intel_completion_audit import native_completion_result
            from intel_gt_wake import verify_wake_checkpoint
            try:
                completion=read_shared(native_completion_result,payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not completion or not completion['native_observation_complete'] or not read_shared(verify_wake_checkpoint,payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True):attention.append('Intel completion prerequisites audit incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel completion prerequisites audit: '+str(error))
        if 'srvros.intel-bcs-reset=blitter-only' in text:
            from intel_bcs_reset import native_bcs_result
            from intel_gt_wake import verify_wake_checkpoint
            try:
                result=native_bcs_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not result or not result['native_complete'] or not verify_wake_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True):attention.append('BCS reset/preservation incomplete or refused')
            except ValueError as error:attention.append('Invalid BCS reset/preservation: '+str(error))
        if 'srvros.intel-reset-ready=request-cancel' in text:
            from intel_reset_ready import native_reset_ready_result
            from intel_gt_wake import verify_wake_checkpoint
            try:
                ready=native_reset_ready_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not ready or not ready['native_complete'] or not verify_wake_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),native=True):attention.append('Intel reset readiness incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel reset readiness: '+str(error))
        if 'srvros.intel-readers=read-only' in text:
            from intel_pinned_readers import native_reader_result,verify_reader_checkpoint
            try:
                result=native_reader_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not result or not result['native_trial_complete'] or not verify_reader_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace')):attention.append('Pinned HDA/display reader trial incomplete or refused')
            except ValueError as error:attention.append('Invalid pinned HDA/display reader trial: '+str(error))
        if 'srvros.intel-hda=lease-trial' in text:
            from intel_hda_lease import native_lease_result,verify_lease_checkpoint
            try:
                lease=native_lease_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not lease or not lease['native_trial_complete'] or not verify_lease_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace')):attention.append('Intel display-HDA maintained lease incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel display-HDA maintained lease: '+str(error))
        if 'srvros.intel-hda=owner-trial' in text:
            from intel_hda_owner import native_owner_result,verify_owner_checkpoint
            try:
                hda_owner=native_owner_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not hda_owner or not hda_owner['native_trial_complete'] or not verify_owner_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace')):attention.append('Intel display-HDA requester trial incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel display-HDA requester trial: '+str(error))
        if 'srvros.intel-hda=read-only' in text:
            from intel_display_hda import native_hda_result,verify_hda_checkpoint
            try:
                hda=native_hda_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not hda or not hda['native_observation_complete'] or not verify_hda_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace')):attention.append('Intel display-HDA census incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel display-HDA census: '+str(error))
        if source_audit_profile and not vtd_profile:
            from intel_source_audit import native_audit_result,verify_audit_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_source_audit=native_audit_result(final)
                verify_audit_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_source_audit['native_complete']:attention.append('Intel held requester/cache/reader audit incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel held requester/cache/reader audit: '+str(error))
        intel_source_engines=None
        if source_engines_profile:
            from intel_source_engines import native_engines_result,verify_engines_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_source_engines=native_engines_result(final)
                verify_engines_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_source_engines['native_complete']:attention.append('Intel original-source engine hold incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-source engine hold: '+str(error))
        intel_source_requester=None
        if source_requester_profile:
            from intel_source_requester import native_requester_result,verify_requester_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_source_requester=native_requester_result(final)
                verify_requester_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_source_requester['native_complete']:attention.append('Intel maintained original-source requester incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel maintained original-source requester: '+str(error))
        intel_startup_transfer=None
        if startup_transfer_profile:
            from intel_startup_transfer import native_transfer_result,verify_transfer_checkpoint
            try:
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_startup_transfer=native_transfer_result(final)
                verify_transfer_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_startup_transfer['native_complete']:attention.append('Intel original-source transfer lifetime incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-source transfer lifetime: '+str(error))
        intel_startup_buffers=None
        if startup_buffers_profile:
            from intel_startup_buffers import native_buffers_result,verify_buffers_checkpoint
            try:
                if buffers_decode_error:raise ValueError(buffers_decode_error)
                final=raw_payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_startup_buffers=native_buffers_result(final)
                verify_buffers_checkpoint(raw_payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_startup_buffers['native_complete']:attention.append('Intel original-source private buffers incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-source private buffers: '+str(error))
        intel_startup_source=None
        if not source_audit_profile and not source_engines_profile and not source_requester_profile and not startup_transfer_profile and not startup_buffers_profile and 'srvros.intel-ring=startup-source-v1' in text:
            from intel_startup_source import native_startup_result,verify_startup_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_startup_source=native_startup_result(final)
                verify_startup_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_startup_source or not intel_startup_source['native_complete']:attention.append('Intel original state-aware startup source incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original startup source: '+str(error))
        intel_nonzero_source=None
        if 'srvros.intel-ring=nonzero-source-v1' in text:
            from intel_nonzero_source import native_source_result,verify_source_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_nonzero_source=native_source_result(final)
                verify_source_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_nonzero_source or not intel_nonzero_source['native_complete']:attention.append('Intel original live post-reset source incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original post-reset source: '+str(error))
        intel_nonzero_reset=None
        if 'srvros.intel-ring=nonzero-reset-v1' in text:
            from intel_nonzero_reset import native_nonzero_result,verify_nonzero_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_nonzero_reset=native_nonzero_result(final)
                verify_nonzero_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_nonzero_reset or not intel_nonzero_reset['native_complete']:attention.append('Intel original nonzero geometry reset incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original nonzero reset: '+str(error))
        intel_entry_requester=None
        if 'srvros.intel-ring=reset-v1' in text and 'srvros.intel-gpu-requester=hold' in text:
            from intel_entry_requester import native_requester_result,verify_requester_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_entry_requester=native_requester_result(final)
                verify_requester_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_entry_requester or not intel_entry_requester['native_complete']:attention.append('Intel original-owner entry/reset/requester incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-owner entry/reset/requester: '+str(error))
        intel_ring_reset=None
        if 'srvros.intel-ring=reset-v1' in text and 'srvros.intel-gpu-requester=hold' not in text:
            from intel_ring_reset import native_reset_result,verify_reset_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_ring_reset=native_reset_result(final)
                verify_reset_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_ring_reset or not intel_ring_reset['native_complete']:attention.append('Intel original-owner entry/reset composition incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-owner entry/reset: '+str(error))
        intel_ring_entry=None
        if 'srvros.intel-ring=entry-v1' in text:
            from intel_ring_entry import native_entry_result,verify_entry_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_ring_entry=native_entry_result(final)
                verify_entry_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_ring_entry or not intel_ring_entry['native_complete']:attention.append('Intel state-aware original-owner ring entry incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel state-aware ring entry: '+str(error))
        intel_ring_transition=None
        if 'srvros.intel-ring=handoff-v1' in text:
            from intel_ring_transition import native_ring_result,verify_ring_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_ring_transition=native_ring_result(final)
                verify_ring_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_ring_transition or not intel_ring_transition['native_complete']:attention.append('Intel original-owner enabled-ring transition incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel enabled-ring transition: '+str(error))
        intel_entry_admit=None
        if 'srvros.intel-admission=disabled-bcs-v1' in text:
            from intel_entry_admission import native_entry_result,verify_entry_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_entry_admit=native_entry_result(final)
                verify_entry_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_entry_admit or not intel_entry_admit['native_complete']:attention.append('Intel original-owner disabled-entry/reset composition incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel entry/reset composition: '+str(error))
        intel_hda_bcs=None
        if 'srvros.intel-hda-bcs=joint-owner-v1' in text:
            from intel_hda_shutdown import native_paired_result,verify_paired_checkpoint
            try:
                final=payload.get('exit.log',b'').decode('utf-8',errors='replace')
                intel_hda_bcs=native_paired_result(final)
                verify_paired_checkpoint(payload.get('session-a.log',b'').decode('utf-8',errors='replace'),final,native=True)
                if not intel_hda_bcs or not intel_hda_bcs['native_complete']:attention.append('Intel original-owner HDA/BCS shutdown incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel original-owner HDA/BCS shutdown: '+str(error))
        intel_blitter=None
        if 'srvros.intel-shutdown=qualify' in text and 'srvros.intel-hda-bcs=joint-owner-v1' not in text:
            from intel_shutdown import native_shutdown_result
            try:
                shutdown=native_shutdown_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not shutdown or not shutdown['native_complete']:attention.append('Intel same-lifetime blitter shutdown incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel same-lifetime shutdown: '+str(error))
        if 'srvros.intel-blitter=retire' in text:
            from intel_blitter import blitter_result
            try:
                intel_blitter=blitter_result(payload.get('exit.log',b'').decode('utf-8',errors='replace'))
                if not intel_blitter or not intel_blitter['complete'] or not intel_wake or not intel_wake['native_wake_complete']:attention.append('Intel blitter/reader trial incomplete or refused')
            except ValueError as error:attention.append('Invalid Intel blitter/reader trial: '+str(error))
        window_proof=None
        if 'srvros.vtd-window=air61-no-read' in text or 'window.log' in payload:
            from hardware_air61_window import window_result
            window_proof=window_result(payload.get('window.log',b'').decode('utf-8',errors='replace'),payload.get('ecam.log',b'').decode('utf-8',errors='replace'),payload.get('exit.log',b'').decode('utf-8',errors='replace'),name)
            if not window_proof or not window_proof['source_completed']:
                attention.append('collection: window-only raw proof missing, refused or incomplete')
        if (source_audit_profile or source_engines_profile or source_requester_profile or startup_buffers_profile or startup_transfer_profile) and intel_wake:
            intel_wake["summary"]["v"]=36 if vtd_profile else 35 if source_audit_profile else 34 if source_engines_profile else 33 if source_requester_profile else 32 if startup_transfer_profile else 31
        if bootstrap_profile and intel_wake:intel_wake["summary"]["v"]=37
        records.append({
            "intel_gt_bootstrap":intel_gt_bootstrap,
            "intel_vtd_drain":intel_vtd_drain,
            "intel_source_audit":intel_source_audit,
            "intel_source_engines":intel_source_engines,
            "intel_source_requester":intel_source_requester,
            "intel_startup_transfer":intel_startup_transfer,
            "intel_startup_buffers":intel_startup_buffers,
            "intel_startup_source":intel_startup_source,
            "intel_nonzero_source":intel_nonzero_source,
            "intel_nonzero_reset":intel_nonzero_reset,
            "intel_entry_requester":intel_entry_requester,
            "intel_ring_reset":intel_ring_reset,
            "intel_ring_entry":intel_ring_entry,
            "intel_ring_transition":intel_ring_transition,
            "intel_entry_admit":intel_entry_admit,
            "intel_hda_bcs":intel_hda_bcs,
            "intel_blitter":intel_blitter,
            "intel_engines":intel_engines,
            "intel_display_capture": intel_display,
            "intel_display_backing": intel_backing,
            "intel_scanout_lifetime": intel_lifetime,
            "intel_memory": intel_memory,
            "intel_dma_observe":intel_dma,"intel_cache":intel_cache,"intel_ggtt_window":intel_window,"intel_handoff":intel_handoff,"intel_gt_preflight":intel_gt,"intel_gt_firmware":intel_firmware,"intel_gt_wake":intel_wake,"intel_joint":intel_joint,"intel_gpu_hold":intel_gpu_hold,
            "air61_window": window_proof,
            "ecam_boot": ecam_proof,
            "posix_capture": posix_proof,
            "storage_wait": storage_wait,
            "battery_preflight": preflight,
            "session": name,
            "releases": releases,
            "files": {key: hashlib.sha256(data).hexdigest() for key, data in payload.items()} |
                     ({'park-timing.log': hashlib.sha256(park_timing).hexdigest()} if park_timing is not None else {}),
            "exit_snapshot_present": "exit.log" in payload,
            "desktop_exit_seen": "deskd: exited" in text,
            "attention": attention,
            "devices": device_summaries(text),
            "desktop_idle_sample": desktop_idle_sample(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "desktop_logger_cost": desktop_logger_cost(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "desktop_worker_sample": desktop_worker_sample(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "power_idle_sample": power_idle_sample(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "battery_transitions": battery_transitions(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "battery_home_work":home_work_proof,"battery_home_transitions":home_transitions_proof,"battery_home_desktop":home_desktop_proof,"battery_home_session":home_session_proof,"battery_home": home_proof,"battery_smbus_files": smbus_files_proof,"battery_smbus": smbus_proof,"battery_smbus_transitions":smbus_transitions_proof,"battery_query": query_proof,
            "battery_controls": controls_proof,
            "battery_app_files": app_files_proof,
            "battery_load": load_proof,
            "battery_text": text_proof,
            "battery_desktop": desktop_proof,
            "battery_filesystem": image_proof,
            "battery_usb_write": write_proof,
            "battery_usb_read": battery_usb_read_result(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "battery_service": battery_service_result(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "battery_diagnostic": battery_diagnostic(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "idle_sample": idle_sample(payload.get("exit.log",b"").decode("utf-8",errors="replace")),
            "probe": sorted(set(line for line in text.splitlines() if line.startswith("laptop-probe:"))),
            "brightness": sorted(set(line for line in text.splitlines() if line.startswith(("backlight:", "deskd: brightness", "desktools: brightness")))),
        })
    report = {"format": "srvros-desktop-collection-v1", "volume": volume,
              "hardware_acceptance": "manual-pending", "sessions": records}
    (destination / "collection.json").write_text(json.dumps(report, indent=2) + "\n")
    return destination, report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--uuid", default="37d8c5d0")
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / "build/desktop-collections")
    args = parser.parse_args()
    try:
        volume = host.volume_id(args.uuid)
        destination, report = collect(host.volume_mount(volume), volume, args.output)
    except (OSError, ValueError, RuntimeError) as error:
        parser.exit(1, f"desktop-collect: {error}\n")
    print(f"desktop-collect: {len(report['sessions'])} sessions copied and verified: {destination}")
    for item in report["sessions"]:
        release = ",".join(item["releases"]) or "unknown"
        print(f"  {item['session']}: release={release}, exit log={'yes' if item['exit_snapshot_present'] else 'missing'}, attention={len(item['attention'])}")
    print("Logs are diagnostic evidence, not an automatic hardware pass.")


if __name__ == "__main__":
    main()
