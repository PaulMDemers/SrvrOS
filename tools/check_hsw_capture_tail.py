#!/usr/bin/env python3
"""Conservative dedicated-profile retention, explicitly not native acceptance."""
import argparse
import hashlib
import json
import re
from pathlib import Path
from collections import Counter
from check_cpu_checkpoint_budget import function,formats
from hardware_haswell_backing import backing_result
import hardware_boot as boot

SOURCES=('kernel/src/main.c','kernel/src/workspace_log.c','kernel/src/scheduler.c',
         'kernel/src/fs/exfat.c','kernel/include/srvros/exfat.h',
         'kernel/diagnostics/haswell_backing_core.c','kernel/diagnostics/haswell_backing_adapter.inc',
         'kernel/include/srvros/haswell_backing.h','tools/hardware_haswell_backing.py','tools/hardware_boot.py','tools/check_hsw_capture_tail.py')

def render(fmt,string_width=32):
    text=re.sub(r'%[udx]',str(2**64-1),fmt).replace('%s','x'*string_width)
    if '%' in text:raise ValueError('unmodeled formatter')
    return text

def postamble_bound():
    main=Path(SOURCES[0]).read_text();log=Path(SOURCES[1]).read_text();sched=Path(SOURCES[2]).read_text();fs=Path(SOURCES[3]).read_text()
    for version in (1,2,3):
        config=boot.limine_config('test',f'ram-usb-v{version}-hsw-laptop-probe-1234abcd-auto-return')
        assert 'srvros.power=' not in config and 'srvros.air61-services=' not in config
        assert 'srvros.bcm4360=' not in config
        assert ('srvros.hsw-cpu-control=read-only' in config)==(version>=2)
    # Account for the separately gated Air6,1 and Air7,2 Home bundles.
    # None of the BCM4360 power modes is enabled by a backing probe.
    assert len(re.findall(r'\bpower_init\s*\(',main))==3
    assert main.count('if(bcm_power)power_init();')==1
    assert re.findall(r'\bbcm_(?:power|discharge)\s*=(?!=)[^;]*;',main)==[
        *(f'bcm_power=cmdline_has_token(cmdline,"srvros.bcm4360={mode}");'
          for mode in ('rc6','idle','park')),
        'bcm_discharge=cmdline_has_token(cmdline,"srvros.bcm4360=discharge");',
        'bcm_power=bcm_discharge || cmdline_has_token(cmdline,"srvros.bcm4360=power");']
    assert 'if(cmdline_has_token(cmdline,"srvros.power=read-only")) power_init();' in main
    assert re.findall(r'\bair61_laptop_services\s*=(?!=)[^;]*;',main)==[
        'air61_laptop_services=air61_session && cmdline_has_token(cmdline,"srvros.air61-services=home");']
    assert re.search(r'#ifdef SRVROS_AIR61_SERVICES\s+if\(air61_laptop_services && '
                     r'display_profile_is_air61_board\(\)\) \{[^{}]*\bpower_init\(\);',main)
    # Power stays disabled in this dedicated profile, so activity/worker rows
    # cannot be emitted by device_checkpoint. Other bounded reports stay intact.
    device=function(log,'device_checkpoint')
    assert 'if(power.state!=POWER_DISABLED)' in device and device.count('scheduler_print_activity();')==1
    d=formats(device);assert len(d)==7 and d[-2].startswith('workspace-devices: power_state=') and d[-1].startswith('workspace-idle:')
    io=formats(function(sched,'scheduler_print_io_owners'))
    assert len(io)==7 and '#define IO_OBSERVE_ROWS 8' in sched
    assert io[0].startswith('scheduler-scan:') and io[1].startswith('scheduler-ready:')
    assert 'for(unsigned i=0;i<3;i++)' in function(sched,'scheduler_print_io_owners')
    costs=formats(function(fs,'exfat_print_costs'));assert len(costs)==2 and '#define EXFAT_COST_ROWS 4' in fs
    enums=Path(SOURCES[4]).read_text();assert len(re.findall(r'EXFAT_IO_(?!PHASE_COUNT)[A-Z]+',re.search(r'enum exfat_io_phase \{([^}]+)',enums)[1]))==4
    # Max uint64 widths; string allowance 32 covers bounded thread names,
    # operation names, save names and the short scope label.
    total=sum(len(render(x,32)) for x in d)
    total+=sum(n*len(render(x,32)) for n,x in zip((1,3,1,8,1,9,1),io))
    total+=4*len(render(costs[0],32))+16*len(render(costs[1],32))
    for name,mult in [('report_save',1),('report_transfers',3)]:
        body=function(log,name) if name=='report_save' else function(log,name)
        fmts=formats(body);assert len(fmts)==1;total+=mult*len(render(fmts[0],32))
    total+=1024 # final snapshot marker and bounded completion/return messages.
    assert total<=32768,total
    return total

def assess(text):
    result=backing_result(text)
    if not result or result['status']!='OBSERVED':raise ValueError('complete source receipt required')
    bound=postamble_bound()
    stressed='synthetic-pre-final:'+'x'*131072+'\n'+text+'synthetic-post-final:'+'x'*32768+'\n'
    tail=stressed.encode()[-65536:].decode(errors='replace')
    records=lambda t:Counter(x for x in t.splitlines() if x.startswith(('hsw-backing:','hsw-backing-meta:','hsw-backing-ptes:','laptop-capture: completed=')))
    same=records(text)==records(tail)
    parsed=backing_result(tail)
    return dict(status='COVERAGE_PASS' if same and parsed and parsed['status']=='OBSERVED' else 'COVERAGE_FAIL',synthetic=True,physical_acceptance=False,tail_bytes=65536,pre_final_chatter=131072,post_final_allowance=32768,source_postamble_bound=bound,raw_records_identical=same,source_sha256={p:hashlib.sha256(Path(p).read_bytes()).hexdigest() for p in SOURCES})

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--log',type=Path,required=True);ap.add_argument('--output',type=Path,required=True);a=ap.parse_args()
    r=assess(a.log.read_text());a.output.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:v for k,v in r.items() if k!='source_sha256'}))
    if r['status']!='COVERAGE_PASS':raise SystemExit(1)
