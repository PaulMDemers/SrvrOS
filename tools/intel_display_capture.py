#!/usr/bin/env python3
"""Validate bounded Intel inherited-display observations, never scanout ownership."""
import argparse
import json
from pathlib import Path
import re

SCHEMAS = {
    'observe': 'v status maps retained capture_writes ownership',
    'identity': 'v sample id class_rev subsystem pch command pm power_valid firmware safe bar0 bar1 bar2 bar3',
    'framebuffer': 'v physical width height pitch bpp model red_size red_shift green_size green_shift blue_size blue_shift',
    'sample': 'v sample begin_us end_us reads before0 before1 before2 before3 after0 after1 after2 after3',
    'pipe': 'v sample pipe source line frames control stride surface offset live cursor_control cursor_base',
    'transcoder': 'v sample transcoder htotal vtotal vblank ddi config',
    'relation': 'v active_planes linear_relation ggtt_backing',
}
STATUSES = {'observed','invalid','identity-refused','access-refused','framebuffer-refused',
            'map-failed','well-off','register-invalid','unstable','clock-invalid','mapping-retained'}
TEXT = {'status', 'ownership', 'ggtt_backing'}


def capture_result(text, *, pro121=False):
    rows = {key: [] for key in SCHEMAS}
    for line in text.splitlines():
        match = re.fullmatch(r'intel-display-([a-z]+): (v=.*)', line)
        if not match:
            continue
        kind, body = match.groups()
        if kind not in SCHEMAS:
            raise ValueError('unknown Intel capture row')
        fields = {}
        for token in body.split():
            key, sep, raw = token.partition('=')
            if not sep or key in fields:
                raise ValueError('malformed/duplicate Intel capture field')
            if key in TEXT:
                if not re.fullmatch('[a-z-]{1,32}', raw):
                    raise ValueError('invalid Intel capture label')
                fields[key] = raw
            else:
                if not re.fullmatch(r'(?:0x[0-9a-fA-F]{1,16}|[0-9]{1,20})', raw):
                    raise ValueError('invalid Intel capture number')
                fields[key] = int(raw, 16 if raw.startswith('0x') else 10)
                if fields[key] >= 1 << 64:
                    raise ValueError('Intel capture number overflow')
        if set(fields) != set(SCHEMAS[kind].split()) or fields['v'] != 1:
            raise ValueError('unsupported/incomplete Intel capture schema')
        rows[kind].append(fields)
    if not any(rows.values()):
        return None
    for key, count in {'observe':1,'identity':2,'framebuffer':1,'sample':2,'pipe':6,'transcoder':8,'relation':1}.items():
        if len(rows[key]) != count:
            raise ValueError('incomplete/duplicate Intel capture rows: '+key)
    summary = rows['observe'][0]
    if summary['status'] not in STATUSES or summary['capture_writes'] or summary['ownership'] != 'none':
        raise ValueError('invalid capture outcome or claimed hardware ownership')
    if summary['maps'] > 9 or summary['retained'] >= 1 << 9:
        raise ValueError('invalid Intel mapping receipt')
    for kind, axes in [('identity',('sample',)),('sample',('sample',)),('pipe',('sample','pipe')),('transcoder',('sample','transcoder'))]:
        expected = {(n,) for n in range(2)} if len(axes)==1 else {(n,i) for n in range(2) for i in range(3 if kind=='pipe' else 4)}
        actual = [tuple(row[axis] for axis in axes) for row in rows[kind]]
        if len(set(actual)) != len(actual) or set(actual) != expected:
            raise ValueError('invalid Intel row identity')
        rows[kind].sort(key=lambda row:tuple(row[axis] for axis in axes))
    relation = rows['relation'][0]
    if relation['ggtt_backing'] != 'unproven' or relation['active_planes'] > 7 or relation['linear_relation'] & ~relation['active_planes']:
        raise ValueError('invalid Intel surface relation')
    observed = summary['status'] == 'observed'
    if observed:
        if summary['maps'] != 9 or summary['retained']:
            raise ValueError('incomplete Intel mapping retirement')
        ids = rows['identity']
        if {k:v for k,v in ids[0].items() if k!='sample'} != {k:v for k,v in ids[1].items() if k!='sample'}:
            raise ValueError('changed Intel identity/access endpoints')
        device, subsystem = (0x162b8086,0x013f106b) if pro121 else (0x16268086,0x011b106b)
        for key, value in {'id':device,'class_rev':0x03000009,'subsystem':subsystem,'pch':0x9cc38086,'firmware':1,'safe':1,'power_valid':1}.items():
            if ids[0][key] != value:
                raise ValueError('unmatched Intel profile/access')
        if ids[0]['pm'] & 3 or not ids[0]['command'] & 2:
            raise ValueError('inaccessible Intel device')
        fb = rows['framebuffer'][0]
        if not (0 < fb['width'] <= 4096 and 0 < fb['height'] <= 4096 and fb['width']*4 <= fb['pitch'] <= 65536):
            raise ValueError('invalid Intel framebuffer dimensions')
        for key,value in {'bpp':32,'model':1,'red_size':8,'red_shift':16,'green_size':8,'green_shift':8,'blue_size':8,'blue_shift':0}.items():
            if fb[key] != value:
                raise ValueError('unsupported Intel framebuffer layout')
        if pro121:
            if [ids[0][f'bar{i}'] for i in range(4)] != [0xc0000004,0,0xb000000c,0]:
                raise ValueError('unexpected Pro12,1 aperture')
            if ((fb['width'],fb['height'],fb['pitch']) != (2560,1600,10240)
                    or fb['physical'] % 4096 or not 0xb0000000 <= fb['physical'] <= 0xc0000000-1600*10240):
                raise ValueError('unexpected Pro12,1 framebuffer')
        samples = rows['sample']
        guards = None
        for sample in samples:
            if sample['reads'] != 58 or not 0 <= sample['end_us']-sample['begin_us'] <= 100000:
                raise ValueError('incomplete/unbounded Intel snapshot')
            before = [sample['before'+str(i)] for i in range(4)]
            after = [sample['after'+str(i)] for i in range(4)]
            if before != after or any(v >= 0xffffffff or not v & (1 << 30) for v in before) or (guards is not None and before != guards):
                raise ValueError('unstable/off Intel power well')
            guards = before
        if not 20000 <= samples[1]['begin_us']-samples[0]['end_us'] <= 100000:
            raise ValueError('invalid Intel sample separation')
        for kind, half, changing in [('pipe',3,{'line','frames'}),('transcoder',4,set())]:
            values = rows[kind]
            for first, second in zip(values[:half],values[half:]):
                if {k:v for k,v in first.items() if k not in changing|{'sample'}} != {k:v for k,v in second.items() if k not in changing|{'sample'}}:
                    raise ValueError('unstable Intel display controls')
                if any(v >= 0xffffffff for k,v in first.items() if k not in {'v','sample','pipe','transcoder'}):
                    raise ValueError('invalid Intel register value')
    result = dict(status=summary['status'],observation_complete=observed,scanout_ownership=False,
                  physical_tearfree=False,rows=rows)
    if pro121 and observed:
        active = linear = 0
        planes = []
        for first, second in zip(rows['pipe'][:3], rows['pipe'][3:]):
            if any(row[key] >= 0xffffffff for row in (first,second) for key in ('line','frames')):
                raise ValueError('invalid display counters')
            control = first['control']
            if not control & (1 << 31):
                continue
            bit = 1 << first['pipe']
            active |= bit
            match = (first['source'] >> 16 & 0x1fff,first['source'] & 0xfff,first['stride']) == (2559,1599,10240)
            if (match and (control >> 26 & 15) == 6 and not control & 0x8400
                    and not first['offset'] and first['surface'] == first['live']
                    and fb['physical'] - 0xb0000000 == first['surface'] & ~4095):
                linear |= bit
            planes.append(dict(pipe=first['pipe'],panel_geometry=match,
                               frame_delta=(second['frames']-first['frames']) & 0xffffffff,
                               scanline_changed=first['line']!=second['line']))
        if (active,linear)!=(relation['active_planes'],relation['linear_relation']):
            raise ValueError('inconsistent Pro12,1 plane relationship')
        result['active_pipes']=planes
        result['inherited_layout']=pro121_layout(rows)
    return result


def pro121_layout(rows):
    """Classify the observed Pro12,1 route only. No backing or ownership inference."""
    # See docs/intel-bdw-primary-range.md for X tiles and the PRI_SURF tail.
    # capture_result has already checked both snapshots for agreement.
    primary = rows['pipe'][0]
    edp = rows['transcoder'][3]
    if (rows['relation'][0]['active_planes'] != 1 or
            rows['framebuffer'][0]['physical'] != 0xb0000000 or
            any(p['cursor_control'] or p['cursor_base'] for p in rows['pipe'][:3]) or
            any(p['control'] for p in rows['pipe'][1:3]) or
            any(t['config'] & (1 << 31) or t['ddi'] & (1 << 31) for t in rows['transcoder'][:3]) or
            (primary['source'],primary['control'],primary['stride'],primary['surface'],
             primary['offset'],primary['live']) != (0x09ff063f,0x98000400,10240,0,0,0) or
            (edp['htotal'],edp['vtotal'],edp['vblank'],edp['ddi'],edp['config']) !=
            (0x0a9f09ff,0x066d063f,0x066d063f,0x82010006,0xc0000000)):
        return None
    height = (primary['source'] & 0xfff) + 1
    htotal = (edp['htotal'] >> 16) + 1
    vtotal = (edp['vtotal'] >> 16) + 1
    image_bytes = ((height + 7) // 8) * 8 * primary['stride']
    pages = (image_bytes + 4095) // 4096
    return dict(tiling='X', horizontal_total=htotal, vertical_total=vtotal,
                blank_lines=vtotal-height, image_bytes=image_bytes, image_pages=pages,
                tail_entries=128, required_translations=pages+128,
                backing_verified=False, flip_allowed=False)


def pro121_backing(text, layout):
    """Decode both passes independently of any ownership or flip decision."""
    lines = [line for line in text.splitlines() if line.startswith('pro121-ggtt:')]
    if not layout or len(lines)!=4 or lines[0]!='pro121-ggtt: begin read-only':
        raise ValueError('missing or unexpected Pro12,1 backing observation')
    # Per pass: three route pages, one fence page, nine table pages,
    # followed by the fence page and the same three route pages.
    summary = re.fullmatch(r'pro121-ggtt: status=1 maps=34 retained=0 fences=(\d+) fenced=1 writes=0 ownership=none',lines[1])
    if not summary or int(summary[1])>32:
        raise ValueError('incomplete Pro12,1 read or mapping retirement')
    samples=[]
    for n,line in enumerate(lines[2:]):
        match=re.fullmatch(rf'pro121-ggtt: pass={n} us=(\d+) reads=(\d+) fb_pages=4000 image=4000 '
                           r'present=(\d+) stolen=(\d+) contiguous=([01]) tail=128 '
                           r'tail_present=(\d+) tail_stolen=(\d+)',line)
        if not match:
            raise ValueError('invalid Pro12,1 backing pass')
        duration,reads,present,stolen,contiguous,tail,tail_stolen=map(int,match.groups())
        if not (0<duration<=100000 and reads==3*layout['required_translations']+212
                and stolen<=present<=4000 and tail_stolen<=tail<=128):
            raise ValueError('invalid Pro12,1 translation counts or time')
        samples.append(dict(duration_us=duration,present=present,stolen=stolen,
                            contiguous=bool(contiguous),tail_present=tail,tail_stolen=tail_stolen))
    if any(samples[0][k]!=samples[1][k] for k in samples[0] if k!='duration_us'):
        raise ValueError('inconsistent Pro12,1 backing passes')
    return dict(stable_reads=True,matching_fences=int(summary[1]),samples=samples,
                ownership_verified=False,flip_allowed=False)


def pro121_fences(text, backing):
    lines=[line for line in text.splitlines() if line.startswith('pro121-fences:')]
    if (backing['matching_fences']!=1 or any(
            row['stolen']!=4000 or row['tail_stolen']!=128 or not row['contiguous']
            for row in backing['samples']) or not 5<=len(lines)<=36
            or lines[0]!='pro121-fences: begin read-only'):
        raise ValueError('missing Pro12,1 fence evidence')
    summary=re.fullmatch(r'pro121-fences: complete=1 reason=([0567]) enabled=(\d+) primary=(\d+) '
                         r'entries=(\d+) usable=(\d+) longest=(\d+) readers=(\d+) aux=(\d+) maps=(\d+) retained=0 '
                         r'first=(\d+) span=4160 fenced=1 writes=0 ownership=none',lines[-1])
    if not summary:
        raise ValueError('incomplete fence audit')
    reason,count,primary,entries,usable,longest,readers,aux,maps,first=map(int,summary.groups())
    if (count!=len(lines)-4 or entries not in (262144,524288,1048576) or maps!=40+2*entries//512
            or readers>39 or aux>7 or usable>=131072 or (usable and usable%256)):
        raise ValueError('invalid fence totals')
    windows={}
    for line in lines[1:-3]:
        row=re.fullmatch(r'pro121-fences: index=(\d+) first=(\d+) end=(\d+) pitch=(\d+) y=([01])',line)
        if not row:
            raise ValueError('invalid fence record')
        index,start,end,pitch,y=map(int,row.groups())
        if (not max(windows,default=-1)<index<32 or not start<end<=entries or not 0<pitch<=262144
                or pitch%128 or any(start<w['end'] and w['first']<end for w in windows.values())):
            raise ValueError('invalid fence boundary')
        windows[index]=dict(first=start,end=end,pitch=pitch,y=y)
    w=windows.get(primary)
    if not w or w['first'] or w['end']<4128 or w['pitch']!=10240 or w['y']:
        raise ValueError('primary fence mismatch')
    for n,line in enumerate(lines[-3:-1]):
        row=re.fullmatch(rf'pro121-fences: pass={n} us=(\d+) reads=(\d+)',line)
        if not row or not 0<int(row[1])<=1500000 or int(row[2])!=3*entries+298:
            raise ValueError('invalid table pass')
    if (reason!=(5 if not usable else 6 if readers or aux else 0 if first else 7)
            or longest>min(65536-w['end'] if w['end']<=65536 else 0,max(0,usable-1))
            or (reason==7 and longest>=4160)
            or first and (longest<4160 or first%64 or first+4160>65536 or usable<4161 or
                          any(first<v['end'] and v['first']<first+4160 for v in windows.values()))):
        raise ValueError('invalid prospective span')
    return dict(windows=windows,primary=primary,entries=entries,reason=reason,usable_limit_pages=usable,
                longest_run_pages=longest,reader_mismatches=readers,aux=aux,candidate_page=first or None,span_pages=4160,
                ownership_verified=False,flip_allowed=False)


def pro121_psr(text, scan):
    """Decode stable Broadwell PSR and page offsets without granting ownership."""
    lines=[line for line in text.splitlines() if line.startswith('pro121-psr:')]
    if len(lines)!=2:
        raise ValueError('expected one stable panel status and one range record')
    status=re.fullmatch(r'pro121-psr: v=1 samples=4 control=(\d+) status=(\d+)',lines[0])
    bounds=re.fullmatch(r'pro121-psr: run_gpu=(\d+)\.\.(\d+) run_data=(\d+)\.\.(\d+) '
                        r'span_gpu=(\d+)\.\.(\d+) span_data=(\d+)\.\.(\d+) ownership=none',lines[1])
    if not status or not bounds:
        raise ValueError('malformed panel or range record')
    ctl,raw=map(int,status.groups())
    if (max(ctl,raw)>=0xffffffff or scan['aux']&6 != ((ctl>>31)<<1 | (4 if raw else 0))):
        raise ValueError('panel status disagrees with fence guards')
    rg,run_end,rd,rt,sg,se,sd,st=map(int,bounds.groups())
    longest=scan['longest_run_pages']
    span=scan['span_pages'] if longest>=scan['span_pages'] else 0
    for gpu,end,data,top,size in ((rg,run_end,rd,rt,longest),(sg,se,sd,st,span)):
        if not size and (gpu or end or data or top):
            raise ValueError('nonempty range for absent run')
        if size and (end-gpu!=size or top-data!=size or not data or top>scan['usable_limit_pages']
                     or gpu%64 or end>65536 or any(gpu<w['end'] and w['first']<end
                                                  for w in scan['windows'].values())):
            raise ValueError('invalid GPU or graphics memory boundary')
    if (scan['candidate_page'] and scan['candidate_page']!=sg
            or span and (sg>rg or (sg==rg and sd!=rd)
                         or (sg<rg and (se>rg or (sd<rt and rd<st))))):
        raise ValueError('inconsistent first span and longest run')
    # i915 intel_psr_regs.h, EDP_PSR_STATUS. Preserve all unknown bits.
    fields=dict(state=raw>>29,link=(raw>>26)&3,max_sleep=(raw>>20)&31,count=(raw>>16)&15,
                aux_error=bool(raw&0x8000),aux_sending=bool(raw&0x1000),
                sending_idle=bool(raw&512),sending_tp2_tp3=bool(raw&256),
                sending_tp1=bool(raw&16),idle_count=raw&15,unknown=raw&~0xedff931f)
    return dict(control=ctl,status=raw,enabled=bool(ctl>>31),fields=fields,
                run_gpu_pages=[rg,run_end],run_stolen_pages=[rd,rt],
                span_gpu_pages=[sg,se],span_stolen_pages=[sd,st],
                ownership_verified=False,flip_allowed=False)


def pro121_cpu(text, scan, psr):
    """Validate the short CPU exclusion attempt, including legitimate refusals."""
    rows=[line for line in text.splitlines() if line.startswith('pro121-cpu:')]
    if (len(rows)!=10 or rows[0]!='pro121-cpu: begin temporary exclusion'
            or scan['reason']!=6 or scan['aux']!=4 or scan['reader_mismatches']
            or scan['entries']!=1048576 or scan['usable_limit_pages']!=16128
            or scan['windows']!={0:dict(first=0,end=8704,pitch=10240,y=0)}
            or (psr['control'],psr['status'])!=(0x100001,0x4000000)
            or psr['run_gpu_pages']!=[8704,16127] or psr['run_stolen_pages']!=[8705,16128]
            or psr['span_gpu_pages']!=[8704,12864] or psr['span_stolen_pages']!=[8705,12865]):
        raise ValueError('incomplete CPU observation or changed layout')
    summary=re.fullmatch(r'pro121-cpu: result=([0567]) stable=1 tagged=(\d+) data=(\d+) aperture=(\d+) '
                         r'data_pat=(\d+) aperture_pat=(\d+) guard_error=(\d+) entered=([01]) '
                         r'checked=([01]) closed=([01]) fenced=1 writes=0 ownership=none',rows[-1])
    if not summary:
        raise ValueError('unstable CPU context, missing fence or uncertain guard')
    code,tagged,data,aperture,dp,ap,err,entered,checked,closed=map(int,summary.groups())
    if (tagged>4160 or max(data,aperture,err)>15
            or any((idx>7 if why==12 else idx!=255) for idx,why in ((dp,data),(ap,aperture)))
            or code!=(5 if tagged<4160 else 6 if data or aperture else 7 if err else 0)
            or bool(err)!=(code==7) or not entered==checked==closed==int(code==0)):
        raise ValueError('inconsistent CPU exclusion result')
    policies=[[],[]]
    # Same architectural combinations as x86_cache_page. All-255 is unknown.
    types={0:[0,1,0,0,0,0],1:[0,1,0,0,1,1],4:[0,1,4,5,4,0],
           5:[0,1,4,5,5,1],6:[0,1,4,5,6,0]}
    for n,line in enumerate(rows[1:-1]):
        view,index=divmod(n,4)
        row=re.fullmatch(rf'pro121-cpu: view={view} index={index} mtrr=(\d+) pat=(\d+) effective=(\d+)',line)
        if not row:
            raise ValueError('missing cache policy')
        mt,pat,eff=map(int,row.groups())
        if (mt,pat,eff)!=(255,255,255):
            if mt not in types or pat not in (0,1,4,5,6,7) or eff!=types[mt][(0,1,4,5,6,7).index(pat)]:
                raise ValueError('invalid cache combination')
            if any(p[0] not in (mt,255) for p in policies[view]) or (
                    view and policies[0][index][1] not in (pat,255)):
                raise ValueError('inconsistent cache observations')
        policies[view].append([mt,pat,eff])
    return dict(result=code,reserved_pages=tagged,walk_results=[data,aperture],
                first_alias_indices=[dp,ap],guard_error=err,temporary_exclusion_closed=bool(closed),
                cache_policies=policies,strict_uc_indices=[i for i in range(4)
                    if all(view[i]==[0,0,0] for view in policies)],
                ownership_verified=False,flip_allowed=False)


def pro121_private(text, cpu):
    rows=[line for line in text.splitlines() if line.startswith('pro121-private:')]
    expected=['pro121-private: begin unbound RAM',
              'pro121-private: checkpoint=0 passes=2 maps=4136 retained=0 hits=0',
              'pro121-private: checkpoint=1 passes=2 maps=4136 retained=0 hits=0',
              'pro121-private: phase=6 reason=0 created=3 scans=2 verified=3 released=3 '
              'fenced=1 bound=0 gpu_writes=0 ownership=ram-only']
    if (rows!=expected or not cpu['temporary_exclusion_closed'] or
            not 0<=text.find('pro121-cpu: result=0 ')<text.find(expected[0])):
        raise ValueError('incomplete private RAM lifecycle, alias conflict or uncertain teardown')
    return dict(driver_pages=4160,pixels_checked=4096000,translation_and_padding_pages=160,
                bands_released=3,ggtt_passes=4,private_cache='WB',gpu_bound=False,
                ownership_verified=False,flip_allowed=False)


def pro121_page(text):
    lines=[line for line in text.splitlines() if line.startswith(('pro121-page:', 'pro121-private:'))]
    if len(lines)!=9 or not lines[0].startswith('pro121-private: begin ') or not lines[8].startswith('pro121-private: phase=6 '):
        raise ValueError('missing page lifecycle')
    samples=[]
    for n,i in enumerate((1,3,4,6)):
        row=re.fullmatch(rf'pro121-page: sample={n} valid=11 drift=0 bme=([01]) pending=([01]) asls=([01]) swsci=([01])',lines[i])
        if not row or (samples and samples[0]!=row.groups()):
            raise ValueError('invalid GPU requester sample')
        samples.append(row.groups())
    for n,i in enumerate((2,5)):
        if not lines[i].startswith(f'pro121-private: checkpoint={n} '):
            raise ValueError('unbracketed GGTT scan')
    row=re.fullmatch(r'pro121-page: slot=([0-9]+) samples=([04]) changed=0 zero=([0-9]+),([0-9]+),([0-9]+),([0-9]+) client=2 writes=0',lines[7])
    if not row:
        raise ValueError('unstable GPU slot or wrong owner')
    slot,count,*zeros=map(int,row.groups())
    if (len(set(zeros))!=1 or zeros[0]>1048576-65536-1 or
            (zeros[0] and not (65536<=slot<=1048575-zeros[0] and count==4)) or
            (not zeros[0] and (slot or count))):
        raise ValueError('inconsistent off-aperture counts')
    bme,pending,asls,swsci=map(int,samples[0])
    return dict(slot=slot or None,zero_entries=zeros[0],bus_master=bme,pending=pending,
                asls_nonzero=asls,swsci_nonzero=swsci,hardware_owner=False,ggtt_writes=0)


def pro121_classification(text,page,scan):
    lines=[line for line in text.splitlines() if line.startswith(('pro121-page:', 'pro121-private:', 'pro121-class:'))]
    if len(lines)!=11 or not lines[7].startswith('pro121-page: slot='):
        raise ValueError('missing or misplaced GGTT classification')
    counts=re.fullmatch(r'pro121-class: passes=4 entries=1048576 drift=0 zero=(\d+) invalid=(\d+) unknown=0 '
                        r'single=(\d+) uniform=(\d+) mixed=(\d+)',lines[8])
    groups=re.fullmatch(r'pro121-class: groups=(\d+) largest=(\d+) flags=(\d+) cross=(\d+) '
                        r'stolen=(\d+) longest=(\d+) writes=0 grant=0',lines[9])
    if not counts or not groups:
        raise ValueError('unstable table, unknown encoding or invalid GGTT classification')
    zero,invalid,single,uniform,mixed=map(int,counts.groups())
    number,largest,flags,cross,stolen,longest=map(int,groups.groups())
    repeated=uniform+mixed
    present=single+repeated
    if (scan['entries']!=1048576 or any(w['end']>65536 for w in scan['windows'].values())
            or zero!=page['zero_entries'] or zero+invalid+present!=983039
            or not bool(number)==bool(repeated) or number>repeated or 2*number>repeated+cross
            or cross>repeated or stolen>present or longest>present or bool(longest)!=bool(present)
            or bool(largest)!=bool(uniform) or largest>uniform or largest*number<uniform
            or (not uniform and flags) or (uniform and (flags>4095 or not flags&1))
            or (longest>1 and longest>max(largest,mixed))):
        raise ValueError('inconsistent GGTT population')
    return dict(zero=zero,nonzero_nonpresent=invalid,present=present,single_reference=single,
                uniform_aliases=uniform,mixed_aliases=mixed,repeated_pages=number,
                largest_uniform_group=largest,group_flags=flags,aperture_or_guard_aliases=cross,
                stolen_references=stolen,longest_identical_run=longest,reuse_allowed=False)


def pro121_shared(text,census,scan,psr):
    lines=[line for line in text.splitlines() if line.startswith(('pro121-class:', 'pro121-shared:', 'pro121-private: phase='))]
    if (len(lines)<4 or not lines[1].startswith('pro121-class: groups=') or
            not lines[-1].startswith('pro121-private: phase=6 ')):
        raise ValueError('missing or misplaced shared page inspection')
    summary=re.fullmatch(r'pro121-shared: valid=1 runs=([0-9]+) aperture=([0-9]+) '
                         r'guard_present=([01]) guard_match=([01]) writes=0 grant=0',lines[2])
    if not summary:
        raise ValueError('incomplete shared page inspection')
    count,total,present,guard=map(int,summary.groups())
    interior=1048576-65536-1
    if (count>32 or count!=len(lines)-4 or guard>present or
            census['repeated_pages']!=1 or census['uniform_aliases']!=interior or
            census['stolen_references']!=interior or census['longest_identical_run']!=interior or
            census['aperture_or_guard_aliases']!=(interior if total or guard else 0)):
        raise ValueError('inconsistent shared page and interior census')
    ranges=[]
    for i,line in enumerate(lines[3:-1]):
        row=re.fullmatch(rf'pro121-shared: run={i} first=([0-9]+) end=([0-9]+)',line)
        if not row:
            raise ValueError('invalid shared page range')
        start,end=map(int,row.groups())
        if not (start<end<=65536) or (ranges and start<=ranges[-1][1]):
            raise ValueError('shared page ranges overlap, touch or exceed aperture')
        ranges.append([start,end])
    window=scan['windows'][scan['primary']]
    boundary=window['end']
    if (len(scan['windows'])!=1 or window['first'] or not 4128<=boundary<=65536 or
            total!=sum(end-start for start,end in ranges)):
        raise ValueError('inconsistent aperture geometry or total')
    def hits(lo,hi):
        return sum(max(0,min(end,hi)-max(start,lo)) for start,end in ranges)
    if hits(0,4000)>1 or hits(*psr['run_gpu_pages']):
        raise ValueError('shared page contradicts contiguous primary or single-reference run')
    return dict(aperture_ranges=ranges,aperture_matches=total,image=hits(0,4000),
                translation_tail=hits(4000,4128),remaining_fence=hits(4128,boundary),
                unfenced=hits(boundary,65536),guard_present=bool(present),guard_match=bool(guard),
                total_references=interior+total+guard,reuse_allowed=False)


def pro121_gt(text,page):
    lines=[line for line in text.splitlines() if line.startswith(('pro121-gt:', 'pro121-private: phase='))]
    for line in lines:
        if line.startswith(('pro121-gt: refused ', 'pro121-gt: retained')):
            raise ValueError(line)
    if len(lines) not in (4,5) or not lines[0].startswith('pro121-private: phase=6 '):
        raise ValueError('missing or misplaced passive GT audit')
    entry=re.fullmatch(r'pro121-gt: enter quiet=([01])',lines[1])
    if not entry:
        raise ValueError('missing GT console admission')
    gt=re.fullmatch(r'pro121-gt: status=1 maps=4 request=([0-9]+) ack=([0-9]+) swsci=([0-9]+) nvs=([01])',lines[2])
    fw=re.fullmatch(r'pro121-gt: fw=([0-5]) maps=([012]) major=([012]) boxes=([0-9]+) nonzero=([0-9]+) '
                    r'retired=([456]) fenced=1 engine_reads=0 writes=0 grant=0',lines[-1])
    if not gt or not fw:
        raise ValueError('GT preflight incomplete, unstable, retained or outside observer scope')
    request,ack,swsci,nvs=map(int,gt.groups())
    status,maps,major,boxes,mask,retired=map(int,fw.groups())
    if (max(request,ack)>=0xffffffff or swsci>65535 or (swsci and not page['swsci_nonzero'])
            or (nvs and not page['asls_nonzero']) or retired!=4+maps or (maps and not nvs)
            or (status==1 and (maps!=2 or not major or boxes>31))
            or (status!=1 and (major or boxes or mask))):
        raise ValueError('inconsistent GT or firmware observation')
    view=refusal=None
    if len(lines)==5:
        row=re.fullmatch(r'pro121-gt: view=([012]) refusal=([0-8])',lines[3])
        if not row:
            raise ValueError('invalid firmware view record')
        kind,reason=map(int,row.groups())
        if ((kind and not nvs) or (maps and not kind) or (reason and status!=2)
                or (status==2 and not reason) or (reason==8 and not kind)
                or (reason==7 and not maps) or (kind and not maps and reason!=8)):
            raise ValueError('inconsistent firmware view or refusal')
        view=('none','unmapped','unique-direct')[kind]
        refusal=(None,'guard','cache-snapshot','cache-policy','physical-walk',
                 'direct-map-identity','direct-map-attributes','view-changed','temporary-map')[reason]
    names=('DRDY','CSTS','CEVT','SCIC','ARDY','ASLC')
    fields=[name for i,name in enumerate(names) if boxes & (1 if i<3 else 2 if i==3 else 4)]
    nonzero=[name for i,name in enumerate(names) if mask & (1<<i)]
    if mask>63 or not set(nonzero).issubset(fields):
        raise ValueError('unadvertised firmware mailbox')
    return dict(console_muted=entry[1]=='1',request=request,ack=ack,swsci_low16=swsci,opregion_nvs=bool(nvs),
                prior_cpu_view=view,view_refusal=refusal,
                firmware_status=('refused','observed','access','read','clock','changed')[status],
                major=major or None,mailboxes=boxes if status==1 else None,
                sampled_fields=fields,nonzero_fields=nonzero,retired=retired,
                queue_state='unobserved',firmware_excluded=False,exclusive_owner=False)


def pro121_session(text, release, require_ggtt=False, require_fences=False, require_psr=False,
                   require_cpu=False, require_private=False, require_page=False, require_classification=False, require_shared=False, require_gt=False):
    from bcm43602_inventory import inventory
    inventory(text,release,require_pins=True)
    cmd = next(line.split() for line in text.splitlines() if line.startswith('cmdline: '))
    if ([v for v in cmd if v.startswith('srvros.pro121-display=')] != ['srvros.pro121-display=observe']
            or any(v.startswith(('srvros.capture=', 'srvros.intel-')) for v in cmd)):
        raise ValueError('unexpected Pro12,1 observer profile')
    prefix = 'intel-boot-claim:'
    if [line for line in text.splitlines() if line.startswith(prefix)] != [
            'intel-boot-claim: v=1 policy=2 client=2 immutable=1 hardware_ownership=0 managed_pages=0']:
        raise ValueError('missing Intel observer claim')
    result = capture_result(text,pro121=True)
    if not result or not result['observation_complete']:
        raise ValueError('incomplete Pro12,1 observation')
    mode=[v for v in cmd if v.startswith('srvros.pro121-ggtt=')]
    fences=[v for v in cmd if v.startswith('srvros.pro121-fences=')]
    memory=[v for v in cmd if v.startswith('srvros.pro121-private=')]
    gt=require_gt or "pro121-gt:" in text
    shared=gt or require_shared or "pro121-shared:" in text
    classify=shared or require_classification or "pro121-class:" in text
    page=classify or require_page or "pro121-page:" in text
    private=page or memory or require_private or 'pro121-private:' in text
    if private and memory!=['srvros.pro121-private=ram']:
        raise ValueError('expected private graphics RAM profile')
    cpu=private or require_cpu or 'pro121-cpu:' in text
    psr=cpu or require_psr or 'pro121-psr:' in text
    scan=psr or fences or require_fences or 'pro121-fences:' in text
    if scan or mode or require_ggtt or 'pro121-ggtt:' in text:
        if mode!=['srvros.pro121-ggtt=read-only']:
            raise ValueError('expected read-only Pro12,1 GGTT profile')
        result['backing_observation']=pro121_backing(text,result['inherited_layout'])
    if scan:
        if fences!=['srvros.pro121-fences=read-only']:
            raise ValueError('expected read-only Pro12,1 fence profile')
        result['fence_observation']=pro121_fences(text,result['backing_observation'])
        if psr:
            result['psr_observation']=pro121_psr(text,result['fence_observation'])
    if cpu:
        result['cpu_observation']=pro121_cpu(text,result['fence_observation'],result['psr_observation'])
    if private:
        result['private_ram']=pro121_private(text,result['cpu_observation'])
    if page:
        result['page_observation']=pro121_page(text)
    if classify:
        result['classification']=pro121_classification(text,result['page_observation'],result['fence_observation'])
    if shared:
        result['shared_page']=pro121_shared(text,result['classification'],result['fence_observation'],result['psr_observation'])
    if gt:
        result['gt_observation']=pro121_gt(text,result['page_observation'])
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log',type=Path,required=True)
    parser.add_argument('--output',type=Path)
    parser.add_argument('--pro121',action='store_true')
    parser.add_argument('--release')
    parser.add_argument('--require-gt',action='store_true')
    parser.add_argument('--require-shared',action='store_true')
    parser.add_argument('--require-classification',action='store_true')
    parser.add_argument('--require-page',action='store_true')
    parser.add_argument('--require-private',action='store_true')
    parser.add_argument('--require-cpu',action='store_true')
    parser.add_argument('--require-psr',action='store_true')
    parser.add_argument('--require-fences',action='store_true')
    parser.add_argument('--require-ggtt',action='store_true')
    args=parser.parse_args()
    if args.pro121 != bool(args.release) or ((args.require_ggtt or args.require_fences or args.require_psr or args.require_cpu or args.require_private or args.require_page or args.require_classification or args.require_shared or args.require_gt) and not args.pro121):
        parser.error('use --pro121 with --release')
    text=args.log.read_text(errors='replace')
    try:
        result=pro121_session(text,args.release,args.require_ggtt,args.require_fences,args.require_psr,args.require_cpu,args.require_private,args.require_page,args.require_classification,args.require_shared,args.require_gt) if args.pro121 else capture_result(text)
    except ValueError as error:
        parser.error(str(error))
    if result is None:parser.error('no Intel capture receipt')
    data=json.dumps(result,indent=2)+'\n'
    if args.output:args.output.write_text(data)
    else:print(data,end='')


if __name__=='__main__':main()
