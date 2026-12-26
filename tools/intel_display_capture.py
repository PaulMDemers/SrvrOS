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


def air71_layout(rows):
    """Compare raw plane observations with the boot framebuffer and Linux EDID."""
    fb = rows['framebuffer'][0]
    active = linear = 0
    planes = []
    for first, last in zip(rows['pipe'][:3], rows['pipe'][3:]):
        control = last['control']
        if not control & (1 << 31):
            continue
        bit = 1 << last['pipe']
        active |= bit
        width = ((last['source'] >> 16) & 0x1fff) + 1
        height = (last['source'] & 0xfff) + 1
        geometry = (width, height, last['stride']) == (fb['width'], fb['height'], fb['pitch'])
        live = last['surface'] == last['live']
        aperture_match = fb['physical'] - 0xb0000000 == (last['surface'] & ~4095)
        if (geometry and live and aperture_match and not last['offset'] and
                (control >> 26) & 15 == 6 and not control & ((1 << 10) | (1 << 15))):
            linear |= bit
        planes.append(dict(pipe=last['pipe'], width=width, height=height,
                           geometry_matches=geometry, tiled=bool(control & (1 << 10)),
                           live_matches=live, aperture_offset_matches=aperture_match,
                           frame_counter_changed=first['frames'] != last['frames'],
                           scanline_changed=first['line'] != last['line']))
    relation = rows['relation'][0]
    if (active, linear) != (relation['active_planes'], relation['linear_relation']):
        raise ValueError('Air7,1 plane relation disagrees with register samples')
    timings = [t['transcoder'] for t in rows['transcoder'][4:]
               if t['config'] & (1 << 31) and t['htotal'] == ((1500-1) << 16 | (1366-1))
               and t['vtotal'] == ((800-1) << 16 | (768-1))]
    return dict(planes=planes, edid_timing_matches=timings, backing_proven=False)


def hotplug_result(text):
    """Check the compressed level trace and replay independent port debounce."""
    headers = [line for line in text.splitlines() if line.startswith('intel-hpd: v=')]
    levels = [line for line in text.splitlines() if line.startswith('intel-hpd-level:')]
    header = re.fullmatch(r'intel-hpd: v=1 status=([a-z-]+) samples=([0-9]{1,3}) retained=([01])',
                          headers[0]) if len(headers) == 1 else None
    if not header or header[1] not in STATUSES or int(header[2]) > 101:
        raise ValueError('invalid hotplug receipt')
    status, samples, retained = header[1], int(header[2]), int(header[3])
    if retained != (status == 'mapping-retained'):
        raise ValueError('inconsistent hotplug mapping retirement')
    if status != 'observed':
        if levels:
            raise ValueError('failed hotplug watch published levels')
        return dict(status=status, samples=samples, retained=retained)
    if samples != 101:
        raise ValueError('incomplete hotplug watch')
    rows = {}
    previous = elapsed = 0
    for line in levels:
        match = re.fullmatch(r'intel-hpd-level: sample=([0-9]{1,3}) us=([0-9]{1,8}) '
                             r'raw=([0-7]) known=([0-7]) high=([0-7]) changed=([0-7])', line)
        if not match:
            raise ValueError('invalid hotplug level')
        n, at, raw, known, high, changed = map(int, match.groups())
        gap = n - previous
        if (n >= samples or at > 11000000 or (rows and gap <= 0) or
                not 100000 * gap <= at - elapsed <= 150000 * gap):
            raise ValueError('invalid hotplug interval')
        rows[n] = at, raw, known, high, changed
        previous, elapsed = n, at
    if 0 not in rows or 100 not in rows:
        raise ValueError('missing hotplug endpoints')
    history, events = [], []
    known = high = raw = 0
    for n in range(samples):
        if n in rows:
            raw = rows[n][1]
        history.append(raw)
        stable = 0 if n < 2 else 7 & ~(raw ^ history[-2]) & ~(raw ^ history[-3])
        changed = known & stable & (high ^ raw)
        if (changed or stable & ~known) and n not in rows:
            raise ValueError('missing hotplug transition')
        known |= stable
        high = high & ~stable | raw & stable
        if n in rows and rows[n][2:] != (known, high, changed):
            raise ValueError('inconsistent hotplug debounce')
        for bit, port in enumerate('BCD'):
            if changed & (1 << bit):
                events.append(dict(port=port, high=bool(high & (1 << bit)), us=rows[n][0]))
    return dict(status=status, samples=samples, retained=retained, known=known, high=high, events=events)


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
    hotplug = False
    observed = summary['status'] == 'observed'
    if observed:
        if summary['maps'] != 9 or summary['retained']:
            raise ValueError('incomplete Intel mapping retirement')
        ids = rows['identity']
        if {k:v for k,v in ids[0].items() if k!='sample'} != {k:v for k,v in ids[1].items() if k!='sample'}:
            raise ValueError('changed Intel identity/access endpoints')
        subsystem = ids[0]['subsystem']
        if pro121:
            if subsystem != 0x013f106b:
                raise ValueError('unmatched Intel profile/access')
        elif subsystem == 0x011a106b:
            options = {line.removeprefix('laptop-capture: boot options=') for line in text.splitlines()
                       if line.startswith('laptop-capture: boot options=')}
            if len(options) != 1:
                raise ValueError('Air7,1 requires one diagnostic command')
            option = options.pop()
            hotplug = bool(re.fullmatch(
                r'srvros\.storage=ram srvros\.workspace-volume=[0-9a-f]{8} '
                r'srvros\.desktop-release=[0-9a-f]{16} srvros\.capture=intel-display '
                r'srvros\.intel-hpd=read-only srvros\.capture-failure=reboot', option))
            if hotplug:
                option = option.replace('srvros.intel-hpd=read-only ', '')
            if option.endswith((' srvros.intel-ring=gt-bootstrap-handoff-v1', ' srvros.intel-ring=gt-bootstrap-wake-check-v1', ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-wpulse-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hreset-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-hwake-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-widget-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-vendor-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-transfer-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3idle-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-d3hot-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-preack-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-crst-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-restart-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-routes-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-codec-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-bcs-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-pch-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c7s-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-depth-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-rtc-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-rc6-idle-v1',
                                ' srvros.intel-ring=gt-bootstrap-wake-check-vcs1-c3-v1',
                                ' srvros.intel-ring=gt-bootstrap-ring-check-v1')):
                from hardware_boot import AIR_OBSERVER, AIR_VCS1_WPULSE, AIR_VCS1_HRESET, AIR_VCS1_HWAKE, AIR_VCS1_WIDGET, AIR_VCS1_VENDOR, AIR_VCS1_TRANSFER, AIR_VCS1_D3IDLE, AIR_VCS1_D3HOT, AIR_VCS1_PREACK, AIR_VCS1_CRST, AIR_VCS1_RESTART, AIR_VCS1_ROUTES, AIR_VCS1_CODEC, AIR_VCS1_BCS, AIR_VCS1_PCH, AIR_VCS1_C7S, AIR_VCS1_DEPTH, AIR_VCS1_RTC, AIR_RC6_IDLE, AIR_VCS1_C3, AIR_VCS1, AIR_WAKE_CHECK, AIR_RING_CHECK, limine_config
                ids_match = re.match(r'srvros\.storage=ram srvros\.workspace-volume=([0-9a-f]{8}) '
                                     r'srvros\.desktop-release=([0-9a-f]{16}) ', option)
                if not ids_match:
                    raise ValueError('missing EFI observer identity')
                volume, release = ids_match.groups()
                prefix = (AIR_RING_CHECK if option.endswith('gt-bootstrap-ring-check-v1') else
                          AIR_VCS1_WPULSE if option.endswith('gt-bootstrap-wake-check-vcs1-wpulse-v1') else
                          AIR_VCS1_HRESET if option.endswith('gt-bootstrap-wake-check-vcs1-hreset-v1') else
                          AIR_VCS1_HWAKE if option.endswith('gt-bootstrap-wake-check-vcs1-hwake-v1') else
                          AIR_VCS1_WIDGET if option.endswith('gt-bootstrap-wake-check-vcs1-widget-v1') else
                          AIR_VCS1_VENDOR if option.endswith('gt-bootstrap-wake-check-vcs1-vendor-v1') else
                          AIR_VCS1_TRANSFER if option.endswith('gt-bootstrap-wake-check-vcs1-transfer-v1') else
                          AIR_VCS1_D3IDLE if option.endswith('gt-bootstrap-wake-check-vcs1-d3idle-v1') else
                          AIR_VCS1_D3HOT if option.endswith('gt-bootstrap-wake-check-vcs1-d3hot-v1') else
                          AIR_VCS1_PREACK if option.endswith('gt-bootstrap-wake-check-vcs1-preack-v1') else
                          AIR_VCS1_CRST if option.endswith('gt-bootstrap-wake-check-vcs1-crst-v1') else
                          AIR_VCS1_RESTART if option.endswith('gt-bootstrap-wake-check-vcs1-restart-v1') else
                          AIR_VCS1_ROUTES if option.endswith('gt-bootstrap-wake-check-vcs1-routes-v1') else
                          AIR_VCS1_CODEC if option.endswith('gt-bootstrap-wake-check-vcs1-codec-v1') else
                          AIR_VCS1_BCS if option.endswith('gt-bootstrap-wake-check-vcs1-bcs-v1') else
                          AIR_VCS1_PCH if option.endswith('gt-bootstrap-wake-check-vcs1-pch-v1') else
                          AIR_VCS1_C7S if option.endswith('gt-bootstrap-wake-check-vcs1-c7s-v1') else
                          AIR_VCS1_DEPTH if option.endswith('gt-bootstrap-wake-check-vcs1-depth-v1') else
                          AIR_VCS1_RTC if option.endswith('gt-bootstrap-wake-check-vcs1-rtc-v1') else
                          AIR_RC6_IDLE if option.endswith('gt-bootstrap-wake-check-rc6-idle-v1') else
                          AIR_VCS1_C3 if option.endswith('gt-bootstrap-wake-check-vcs1-c3-v1') else
                          AIR_VCS1 if option.endswith('gt-bootstrap-wake-check-vcs1-v1') else
                          AIR_WAKE_CHECK if option.endswith('gt-bootstrap-wake-check-v1') else AIR_OBSERVER)
                profile = prefix + 'laptop-probe-' + volume + '-auto-return'
                if option != limine_config(release, profile).split('cmdline: ')[1].splitlines()[0]:
                    raise ValueError('wrong EFI observer command')
                option = option.partition(' srvros.intel-wake=')[0] + ' srvros.capture-failure=reboot'
            if option.endswith(' srvros.intel-gpu-requester=hold'):
                from intel_joint import joint_recipe
                joint_recipe(option, requester_hold=True)
                option = option.removesuffix(' srvros.intel-gpu-requester=hold')
            if option.endswith(' srvros.intel-joint=hda-claim'):
                from intel_joint import joint_recipe
                joint_recipe(option)
                option = option.removesuffix(' srvros.intel-joint=hda-claim')
            if option.endswith(' srvros.intel-rehold=request-cancel'):
                option = option.removesuffix(' srvros.intel-rehold=request-cancel')
                if not option.endswith(' srvros.intel-interval=read-only'):
                    raise ValueError('rehold requires interval command')
            if option.endswith(' srvros.intel-interval=read-only'):
                option = option.removesuffix(' srvros.intel-interval=read-only')
                if not option.endswith('srvros.intel-held-requester=read-only srvros.intel-bcs-reset=held-blitter-only srvros.intel-engines-prepare=request-cancel srvros.capture-failure=reboot'):
                    raise ValueError('interval requires the exact held reset command')
            if option.endswith(' srvros.intel-ring=entry-v1'):
                from intel_ring_entry import entry_recipe
                entry_recipe(option)
                option = option.removesuffix(' srvros.intel-ring=entry-v1')
            if not re.fullmatch(
                    r'srvros\.storage=ram srvros\.workspace-volume=[0-9a-f]{8} '
                    r'srvros\.desktop-release=[0-9a-f]{16} srvros\.capture=intel-display '
                    r'(?:srvros\.intel-backing=read-only (?:srvros\.(?:intel-lifetime=shadow|'
                    r'intel-dma=read-only|intel-cache=read-only srvros\.intel-window=read-only'
                    r'(?: srvros\.intel-handoff=qualify(?: srvros\.intel-gt-preflight=read-only'
                    r'(?: srvros\.intel-firmware=read-only'
                    r'(?: srvros\.intel-hda=read-only| srvros\.intel-hda=owner-trial srvros\.intel-hda-policy=cooperative-efi-v1'
                    r'| srvros\.intel-hda=lease-trial srvros\.intel-hda-policy=cooperative-efi-v1'
                    r'(?: srvros\.intel-readers=read-only)?| srvros\.intel-wake=trial'
                    r'(?: srvros\.intel-engines=read-only(?: srvros\.intel-(?:(?:shutdown=qualify srvros\.intel-)?blitter=retire|completion=read-only(?: srvros\.intel-(?:takeover=preflight(?: srvros\.intel-(?:(?:held-requester=read-only srvros\.intel-(?:bcs-reset=held-blitter-only srvros\.intel-)?)?engines-prepare=request-cancel|requester=read-only))?|reset-ready=request-cancel|bcs-reset=blitter-only srvros\.intel-shutdown=observe-disabled))?))?)?)?)?)?)?) )?)?'
                    r'srvros\.capture-failure=reboot', option):
                raise ValueError('Air7,1 requires an exact diagnostic command')
            if [ids[0]['bar'+str(i)] for i in range(4)] != [0xc0000004,0,0xb000000c,0]:
                raise ValueError('unexpected Air7,1 BAR layout')
            fb = rows['framebuffer'][0]
            if ((fb['width'],fb['height'],fb['pitch']) != (1366,768,5632) or fb['physical'] % 4096
                    or not 0xb0000000 <= fb['physical'] <= 0xc0000000 - 5632*768):
                raise ValueError('unexpected Air7,1 framebuffer')
        elif subsystem != 0x011b106b:
            raise ValueError('unmatched Intel subsystem')
        for key, value in {'id':0x162b8086 if pro121 else 0x16268086,'class_rev':0x03000009,'pch':0x9cc38086,'firmware':1,'safe':1,'power_valid':1}.items():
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
    if observed and subsystem == 0x011a106b:
        result['air71_layout'] = air71_layout(rows)
    if hotplug:
        result['hotplug'] = hotplug_result(text)
    elif any(line.startswith(('intel-hpd: v=', 'intel-hpd-level:')) for line in text.splitlines()):
        raise ValueError('unexpected hotplug observation')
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


def pro121_private(text, cpu, require_pair=False):
    rows=[line for line in text.splitlines() if line.startswith(('pro121-private:', 'pro121-pair:', 'pro121-scan-end:'))]
    paired=require_pair or 'pro121-pair:' in text
    expected=['pro121-private: begin unbound RAM',
              'pro121-private: checkpoint=0 passes=2 maps=4136 retained=0 hits=0',
              'pro121-private: checkpoint=1 passes=2 maps=4136 retained=0 hits=0',
              'pro121-private: phase=6 reason=0 created=3 scans=2 verified=3 released=3 '
              'fenced=1 bound=0 gpu_writes=0 ownership=ram-only']
    if paired:
        expected[-1]=expected[-1].replace('created=3','created=6').replace('verified=3 released=3','verified=6 released=6')
        expected.insert(3,'pro121-pair: ram_model=1 first=65536 second=69760 pages=4160 '
                        'mapped=8320 checked=8320 restored=8320 retired=1 gpu_writes=0 hardware_owner=0 flips=0')
        expected.insert(2,'pro121-scan-end: checkpoint=0 views=1 completed=1 phase=3 ok=1')
        expected.insert(4,'pro121-scan-end: checkpoint=1 views=1 completed=2 phase=6 ok=1')
    if (rows!=expected or not cpu['temporary_exclusion_closed'] or
            not 0<=text.find('pro121-cpu: result=0 ')<text.find(expected[0])):
        raise ValueError('incomplete private RAM lifecycle, alias conflict or uncertain teardown')
    count=2 if paired else 1
    return dict(driver_pages=count*4160,pixels_checked=count*4096000,translation_and_padding_pages=count*160,
                surfaces=count,shadow_entries_restored=8320 if paired else 0,
                bands_released=count*3,ggtt_passes=4,private_cache='WB',gpu_bound=False,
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


def pro121_idle_messages(words):
    # BDW PRM 2c pp. 805-814. Packet order follows MMIO, not GAM request bits.
    # Bit 3 is meaningful for the render fixed-function pipe only.
    return [dict(register='MSG_IDLE_'+name, offset=0x8000+4*i,
                 idle=bool(word & 1), gt_c6_allowed=bool(word & 2),
                 primary_gate_allowed=bool(word & 4),
                 secondary_gate_allowed=bool(word & 8) if i==0 else None,
                 go_ack=bool(word & 16), flush_block_ack=bool(word & 32))
            for i,(name,word) in enumerate(zip(('CS','VCS0','VCS1','BCS','VECS'),words))]


def pro121_traffic(text):
    rows=[line for line in text.splitlines() if line.startswith('pro121-traffic:')]
    if len(rows)!=11 or rows[0]!='pro121-traffic: passes=2 words=23 requests=0 grants=0':
        raise ValueError('incomplete Pro traffic baseline')
    samples=[]
    for n in range(2):
        v=[]
        for j in range(5):
            chunks=3 if j==4 else 5
            pattern=rf'pro121-traffic: pass={n} first={5*j} data='+','.join([r'([0-9]+)']*chunks)
            match=re.fullmatch(pattern,rows[1+5*n+j])
            if not match or any(int(x)>=0xffffffff for x in match.groups()):
                raise ValueError('invalid traffic register group')
            v.extend(map(int,match.groups()))
        reset=bool((v[0]|v[20])&0xff00 or (v[2]|v[22])&0xdf4 or v[18]&0x41 or v[19]&0xa0)
        arbiter=all((v[i]&0x5f)==0x5f for i in (0,1,20,21))
        engines=all((x&0x30)==0x10 for x in v[3:8])
        widi=bool(v[8]&v[10]&0x10)
        samples.append(dict(raw=v, idle_messages=pro121_idle_messages(v[3:8]), reset_overlap=reset, arbiter_open=arbiter, engines_open=engines,
                            widi_open=widi, l3_quiet=not (v[9]&3), gam_idle=bool(v[15]&1),
                            media_outstanding=[(x>>16)&255 for x in v[11:15]],
                            slice_mask=(v[16]>>25)&7, powered_mask=v[17]&7,
                            bracket_stable=v[:3]==v[20:] and v[8]==v[10]))
    # Keep raw stability strict. A busy indication cannot establish who used
    # the pipeline or whether traffic stopped between these observations.
    delta=[a^b for a,b in zip(samples[0]['raw'],samples[1]['raw'])]
    changed=[i for i,x in enumerate(delta) if x]
    return dict(samples=samples,stable=not changed,changed_words=changed,
                engine_xor=delta[3:8],
                idle_message_only=bool(changed) and all(3<=i<8 and delta[i]<=15 for i in changed),
                engine_ack_stable=all(not (x&0x30) for x in delta[3:8]),
                traffic_held=False,
                memory_retired=False,invalidation_issued=False,mapping_allowed=False)


def pro121_timeline(text, wake, retirement):
    rows=[line for line in text.splitlines() if line.startswith('pro121-time:')]
    if len(rows)!=7 or rows[0]!='pro121-time: samples=6 complete=1':
        raise ValueError('missing or incomplete Pro engine timeline')
    windows=[[],[]]
    last=0
    for k,line in enumerate(rows[1:]):
        window,point=divmod(k,3)
        pattern=(rf'pro121-time: window={window} point={point} start_us=(\d+) end_us=(\d+) idle='
                 + ','.join([r'(\d+)']*5))
        match=re.fullmatch(pattern,line)
        if not match:
            raise ValueError('invalid Pro engine sample order or width')
        start,end,*words=map(int,match.groups())
        if (not last<start<=end<=wake['elapsed_us'] or start>200000 or end-start>1000
                or any(word>=0xffffffff for word in words)):
            raise ValueError('invalid Pro engine timestamp or read')
        last=end
        windows[window].append(dict(start_us=start,end_us=end,raw=words,
                                    engines=pro121_idle_messages(words)))
    audit,quiet=windows
    offsets=[[s['start_us']-w[0]['start_us'] for s in w] for w in windows]
    if offsets[0][2]>40000 or audit[-1]['end_us']-audit[0]['start_us']>retirement['elapsed_us']:
        raise ValueError('engine timeline exceeds completion interval')
    lag=[q-a for a,q in zip(*offsets)]
    if min(lag)<0:
        raise ValueError('quiet sample precedes target')
    def changes(w):
        return [[x^y for x,y in zip(a['raw'],b['raw'])] for a,b in zip(w,w[1:])]
    return dict(audit=audit,quiet=quiet,audit_xor=changes(audit),quiet_xor=changes(quiet),
                offsets_us=offsets,quiet_lag_us=lag,timing_matched=max(lag)<=1000,
                engine_ack_open=all((x&0x30)==0x10 for w in windows for s in w for x in s['raw']),
                mapping_allowed=False)


def pro121_retirement(text, wake):
    rows=[line for line in text.splitlines() if line.startswith('pro121-retire:')]
    if len(rows)!=15 or rows[0]!=('pro121-retire: samples=2 reads=92 reason=0 complete=1 drift=0 '
                                  'open=255 retired=0 tlb_writes=0 sa_writes=0 grant=0'):
        raise ValueError('incomplete retirement observation or inconsistent queue census')
    def fields(index, pattern):
        match=re.fullmatch('pro121-retire: '+pattern,rows[index])
        if not match or any(int(v)>=0xffffffff for v in match.groups()):
            raise ValueError('invalid retirement record')
        return tuple(map(int,match.groups()))
    primary,cursor,sprite,mismatch,changed,tp0,tp1=fields(1,
        r'primary=([0-7]) cursor=([0-7]) sprite=([0-7]) mismatch=([0-7]) changed=([0-7]) tp=(0|256),(0|256) sa=0,0')
    us,en,pending,flip,tlb,idle=fields(2,
        r'us=(\d+) enabled=(\d+) pending=(\d+) flip=(\d+) tlb=(\d+) idle=(\d+)')
    if not 0<us<=min(100000,wake['elapsed_us']) or not wake['stable'] or (en,pending)!=(wake['enabled'],wake['pending']):
        raise ValueError('inconsistent completion timing or engine masks')
    samples=[]
    for n in range(2):
        base=3+6*n
        ctx=fields(base,rf'pass={n} rcs=(\d+),(\d+),(\d+) bcs=(\d+),(\d+),(\d+)')
        engines=[fields(base+1+e,rf'pass={n} engine={e} wait=(\d+) reg={reg} tlb=([01])')
                 for e,reg in enumerate((0x4260,0x4264,0x4270,0x4268,0x426c))]
        samples.append((ctx,engines))
    idle_mask=((ctx[0]>>9)&1)|((ctx[3]>>8)&2)
    if (samples[0]!=samples[1] or idle!=idle_mask or
            flip!=sum(1<<e for e,(wait,_) in enumerate(engines) if wait) or
            tlb!=sum(bit<<e for e,(_,bit) in enumerate(engines))):
        raise ValueError('unstable or inconsistent completion observation')
    return dict(primary=primary,cursor=cursor,sprite=sprite,mismatch=mismatch,changed=changed,
                transactions_pending=[bool(tp0),bool(tp1)],sa_reads=[0,0],elapsed_us=us,
                context=ctx,engines=engines,parser_idle=idle,tlb_pending=tlb,flip_wait=flip,
                obligations_open=255,readers_retired=False,invalidation_issued=False,mapping_allowed=False)


def pro121_wake(text):
    rows=[line for line in text.splitlines() if line.startswith(('pro121-wake:', 'pro121-queue:'))]
    count=16 if 'pro121-traffic:' in text else 14 if 'pro121-retire:' in text else 9
    if len(rows)!=12 or rows[0]!=f'pro121-wake: phase=8 maps={count} retired={count} writes=3 reason=0 released=1 mapping_writes=0':
        raise ValueError('missing clean Pro wake release or complete census')
    m=re.fullmatch(r'pro121-wake: request=(\d+) ack=0 thread=(\d+) polls=(\d+) elapsed_us=(\d+) '
                   r'reads=60 observed=1 stable=([01]) enabled=(\d+) pending=(\d+)',rows[1])
    if not m:
        raise ValueError('incomplete wake state')
    req,thread,polls,us,stable,enabled,pending=map(int,m.groups())
    if req>0xffffffff or req&65535 or thread>0xffffffff or thread&7 or not 3<=polls<=12288 or not 0<us<=300000:
        raise ValueError('unexpected wake state or timing')
    samples=[{},{}]
    en=busy=0
    for i,line in enumerate(rows[2:]):
        n,e=divmod(i,5)
        name,base=(('rcs0',0x2000),('vcs0',0x12000),('vecs0',0x1a000),('vcs1',0x1c000),('bcs0',0x22000))[e]
        m=re.fullmatch(f'pro121-queue: pass={n} base={base} '+r'tail=(\d+) head=(\d+) start=(\d+) ctl=(\d+) lo=(\d+) hi=(\d+)',line)
        if not m or any(int(v)>=0xffffffff for v in m.groups()):
            raise ValueError('invalid engine group')
        tail,head,start,ctl,lo,hi=map(int,m.groups())
        samples[n][name]=dict(tail=tail,head=head,start=start,ctl=ctl,lo=lo,hi=hi)
        if ctl&1:
            en|=1<<e
        if lo&0xc01c or (tail&0x1ffff8)!=(head&0x1ffffc):
            busy|=1<<e
    if (stable,enabled,pending)!=(samples[0]==samples[1],en,busy):
        raise ValueError('inconsistent engine flags')
    return dict(released=True,elapsed_us=us,polls=polls,request=req,ack=0,thread=thread,samples=samples,
                stable=bool(stable),enabled=en,pending=busy,firmware_excluded=False,exclusive_owner=False)


def pro121_guards(text,wake,timeline):
    rows=[line for line in text.splitlines() if line.startswith('pro121-guard:')]
    header=re.fullmatch(r'pro121-guard: awake_us=(\d+) samples=10 complete=1 slot_us=2500',
                        rows[0] if rows else '')
    if len(rows)!=11 or not header or not int(header[1]):
        raise ValueError('incomplete Pro wake guard comparison')
    awake=int(header[1])
    blocks=[[],[]]
    gaps=[]
    totals={name:dict(intervals=0,busy_endpoints=0,changed_idle_bits=0,
                      became_busy=0,became_idle=0) for name in ('usual','extra')}
    fits=True
    last=awake
    for i,line in enumerate(rows[1:]):
        block,point=divmod(i,5)
        if i==5:
            if last>=timeline['audit'][0]['start_us']:
                raise ValueError('early guard series overlaps audit')
            last=timeline['quiet'][-1]['end_us']
        extra=((0,2,0,0,2),(0,0,2,2,0))[block][point]
        pattern=(rf'pro121-guard: block={block} point={point} extra={extra} '
                 r'extra_us=(\d+) start_us=(\d+) end_us=(\d+) idle='
                 + ','.join([r'(\d+)']*5))
        match=re.fullmatch(pattern,line)
        if not match:
            raise ValueError('invalid Pro guard schedule')
        duration,start,end,*words=map(int,match.groups())
        if (not last<=start<=end<=wake['elapsed_us'] or (i and start==last)
                or start>200000 or end-start>1000 or any(x>=0xffffffff for x in words)
                or bool(duration)!=bool(extra) or duration>start-last):
            raise ValueError('invalid Pro guard timing or read')
        sample=dict(start_us=start,end_us=end,extra_checks=extra,extra_us=duration,
                    raw=words,engines=pro121_idle_messages(words))
        if point:
            gap=start-last
            if gap<2500:
                raise ValueError('short Pro guard slot')
            gaps.append(gap)
            fits &= duration<=2500
            prev=blocks[block][-1]['raw']
            sample['xor']=[a^b for a,b in zip(prev,words)]
            group=totals['extra' if extra else 'usual']
            group['intervals']+=1
            group['busy_endpoints']+=sum(not (x&1) for x in words)
            group['changed_idle_bits']+=sum(x&1 for x in sample['xor'])
            group['became_busy']+=sum((a&1) and not (b&1) for a,b in zip(prev,words))
            group['became_idle']+=sum((b&1) and not (a&1) for a,b in zip(prev,words))
        blocks[block].append(sample)
        last=end
    delay=blocks[0][0]['start_us']-awake
    return dict(awake_us=awake,first_delay_us=delay,early=blocks[0],late=blocks[1],
                groups=totals,gaps_us=gaps,extra_checks_fit=fits,
                timing_matched=fits and delay<=1000 and max(gaps)-min(gaps)<=1000,
                engine_ack_open=all((x&0x30)==0x10 for b in blocks for s in b for x in s['raw']),
                cause_established=False,mapping_allowed=False)


def pro121_blitter(text,wake,guards,timeline):
    rows=[line for line in text.splitlines() if line.startswith('pro121-bcs:')]
    if len(rows)!=6 or rows[0]!='pro121-bcs: samples=5 complete=1 base=139264 writes=0':
        raise ValueError('missing or incomplete Pro blitter sequence')
    labels=('awake','after_early_checks','census_0','census_1','after_late_checks')
    keys=('tail','head','start','ctl','lo','hi')
    samples=[]
    changes=[]
    last=guards['awake_us']
    for i,label in enumerate(labels):
        pattern=(rf'pro121-bcs: point={i} begin_us=(\d+) end_us=(\d+) '+
                 ' '.join(k+r'=(\d+)' for k in keys))
        m=re.fullmatch(pattern,rows[i+1])
        if not m:
            raise ValueError('invalid Pro blitter sequence order')
        begin,end,*words=map(int,m.groups())
        if (not last<=begin<=end<=wake['elapsed_us'] or (i and begin==last) or
                begin>200000 or end-begin>1000 or any(x>=0xffffffff for x in words)):
            raise ValueError('invalid Pro blitter timestamp or register')
        raw=dict(zip(keys,words))
        if i in (2,3) and raw!=wake['samples'][i-2]['bcs0']:
            raise ValueError('Pro blitter census mismatch')
        tail,head,start,ctl,lo,hi=words
        if i:
            prev=samples[-1]
            fields=[k for k in keys if raw[k]!=prev['raw'][k]]
            if fields:
                changes.append(dict(before=prev['point'],after=label,fields=fields,
                                    earliest_us=prev['begin_us'],latest_us=end))
        samples.append(dict(point=label,begin_us=begin,end_us=end,raw=raw,
                            enabled=bool(ctl&1),
                            pending=bool(lo&0xc01c or (tail&0x1ffff8)!=(head&0x1ffffc))))
        last=end
    if (samples[0]['begin_us']-guards['awake_us']>1000 or
            samples[0]['end_us']>guards['early'][0]['start_us'] or
            samples[1]['begin_us']<guards['early'][-1]['end_us'] or
            samples[3]['end_us']>timeline['audit'][0]['start_us'] or
            samples[4]['begin_us']<guards['late'][-1]['end_us']):
        raise ValueError('Pro blitter samples outside verified wake and guard boundaries')
    return dict(samples=samples,changes=changes,first_delay_us=samples[0]['begin_us']-guards['awake_us'],
                retirement_proved=False,mapping_allowed=False)


def pro121_initialization(text, wake, completion, bcs, require_port=False):
    ports=[line for line in text.splitlines() if line.startswith('pro121-port:')]
    if (ports or require_port) and ports!=[
            'pro121-port: bcs_sealed=1 firmware_excluded=0 peers_excluded=0 grant=0']:
        raise ValueError('Missing or invalid Pro software port exclusion')
    rows=[line for line in text.splitlines() if line.startswith('pro121-init:')]
    if len(rows)!=1:
        raise ValueError('missing or duplicate Pro initialization record')
    row=re.fullmatch(r'pro121-init: state=([012]) first=16111 pages=16 protected=1 '
                     r'backing=1 writes=0 retire=0 grant=0',rows[0])
    if not row:
        raise ValueError('unverified Pro firmware ring reservation')
    disabled=dict(tail=0,head=0,start=0,ctl=0,lo=1,hi=0)
    enabled=dict(disabled,start=0x03eef000,ctl=0xf001)
    initial=bcs['samples'][0]['raw']
    state=1 if initial==disabled else 2 if initial==enabled else 0
    if (any(s['raw']!=initial for s in bcs['samples']) or
            any(q[name]!=(initial if name=='bcs0' else disabled)
                for q in wake['samples'] for name in q) or
            wake['pending'] or not wake['stable'] or completion['parser_idle']!=3 or
            completion['primary']!=1 or any(completion['transactions_pending']) or
            any(completion[k] for k in ('cursor','sprite','changed','mismatch','flip_wait','tlb_pending'))):
        state=0
    if state!=int(row[1]):
        raise ValueError('Pro initialization disagrees with queue or reader evidence')
    policy=dict(state=('blocked','preserve_disabled','preserve_firmware')[state],
                reserved_gpu_pages=[16111,16127],reserved_stolen_pages=[16112,16128],
                protected_bytes=65536,retirement_allowed=False,mapping_allowed=False)
    if ports:
        policy.update(bcs_software_sealed=True, firmware_excluded=False, peers_excluded=False)
    return policy


def pro121_session(text, release, require_ggtt=False, require_fences=False, require_psr=False,
                   require_cpu=False, require_private=False, require_page=False, require_classification=False, require_shared=False, require_gt=False, require_pair=False, require_wake=False, require_retirement=False, require_traffic=False, require_timeline=False, require_guards=False, require_blitter=False, require_init=False, require_port=False):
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
    wake_options=[v for v in cmd if v.startswith('srvros.pro121-wake=')]
    auto='srvros.pro121-cycle=auto' in cmd
    init=require_port or require_init or "pro121-init:" in text or "pro121-port:" in text
    blitter=init or require_blitter or "pro121-bcs:" in text
    guards=blitter or require_guards or "pro121-guard:" in text
    timeline=guards or require_timeline or "pro121-time:" in text
    traffic=timeline or auto or require_traffic or "pro121-traffic:" in text
    retirement=traffic or require_retirement or "pro121-retire:" in text
    wake=retirement or require_wake or wake_options or 'pro121-wake:' in text or 'pro121-queue:' in text
    if wake:
        from hardware_boot import limine_config
        profile='auto' if auto else 'wake'
        expected=limine_config(release,f'ram-usb-v1-pro121-{profile}-desktop-8adf57e0').split('cmdline: ')[1].splitlines()[0]
        if cmd!=['cmdline:']+expected.split():
            raise ValueError('unexpected wake recipe')
    pair=wake or require_pair or "pro121-pair:" in text
    gt=pair or require_gt or "pro121-gt:" in text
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
        result['private_ram']=pro121_private(text,result['cpu_observation'],pair)
    if page:
        result['page_observation']=pro121_page(text)
    if classify:
        result['classification']=pro121_classification(text,result['page_observation'],result['fence_observation'])
    if shared:
        result['shared_page']=pro121_shared(text,result['classification'],result['fence_observation'],result['psr_observation'])
    if gt:
        result['gt_observation']=pro121_gt(text,result['page_observation'])
    if wake:
        result['wake']=pro121_wake(text)
    if retirement:
        result['retirement_observation']=pro121_retirement(text,result['wake'])
    if traffic:
        result['traffic_observation']=pro121_traffic(text)
    if timeline:
        if not auto:
            raise ValueError('unexpected timeline outside automatic Pro trial')
        comparison=pro121_timeline(text,result['wake'],result['retirement_observation'])
        if require_timeline and not comparison['timing_matched']:
            raise ValueError('quiet interval missed the 1 ms comparison tolerance')
        result['engine_timeline']=comparison
        if guards:
            series=pro121_guards(text,result['wake'],comparison)
            if require_guards and not series['timing_matched']:
                raise ValueError('Pro guard timing mismatch, inspect without --require-guards')
            result['guard_comparison']=series
            if blitter:
                result['blitter_sequence']=pro121_blitter(text,result['wake'],series,comparison)
                if init:
                    policy=pro121_initialization(text,result['wake'],result['retirement_observation'],
                                                 result['blitter_sequence'],require_port)
                    if (require_init or require_port) and policy['state']=='blocked':
                        raise ValueError('Pro queue state blocked initialization')
                    result['initialization']=policy
    return result


def air71_trial_result(data, release, volume, *, backing=False, shadow=False, dma=False, window=False, handoff=False, gt=False, firmware=False, wake=False, engines=False, blitter=False, hda=False, hda_owner=False, hda_lease=False, readers=False, completion_audit=False, reset_ready=False, shutdown=False, bcs_reset=False, takeover=False, prepare=False, requester=False, held_requester=False, ring_entry=False, held_reset=False, held_interval=False, rehold=False, joint=False, gpu_hold=False):
    """Bind both snapshots to the recorded observation, including handled refusals."""
    audio_modes = sum((hda, hda_owner, hda_lease, readers))
    if audio_modes and (not firmware or wake or audio_modes != 1):
        raise ValueError('display-HDA requires the isolated firmware observer')
    if ring_entry and (not completion_audit or takeover or reset_ready or bcs_reset):
        raise ValueError('ring entry needs isolated completion audit')
    if gpu_hold and not joint:
        raise ValueError('GPU hold requires joint lifetime')
    if joint and not rehold:
        raise ValueError('joint requires rehold')
    if rehold and not held_interval:
        raise ValueError('rehold requires held interval')
    if held_interval and not held_reset:
        raise ValueError('held interval requires held reset')
    if held_reset and not held_requester:
        raise ValueError('held reset requires held requester')
    if held_requester and not prepare:
        raise ValueError("held requester needs preparation")
    if requester and (not takeover or prepare):
        raise ValueError('PCI requester needs isolated takeover')
    if prepare and not takeover:
        raise ValueError('engine preparation requires takeover')
    if takeover and (not completion_audit or reset_ready or bcs_reset):
        raise ValueError('takeover requires isolated completion audit')
    if bcs_reset and (not completion_audit or reset_ready):
        raise ValueError('BCS reset requires isolated completion audit')
    if reset_ready and not completion_audit:
        raise ValueError('reset readiness requires completion audit')
    if completion_audit and (not engines or blitter):
        raise ValueError('completion audit requires isolated engine observation')
    if shutdown and not blitter:
        raise ValueError('shutdown requires the blitter and post-census image')
    if blitter and not engines:
        raise ValueError('blitter requires engine census')
    if engines and not wake:
        raise ValueError('engine census requires wake')
    if wake and not firmware:
        raise ValueError('wake requires firmware census')
    if firmware and not gt:
        raise ValueError('firmware requires GT preflight')
    if (gt and not handoff) or (handoff and not window) or sum((shadow, dma, window)) > int(backing):
        raise ValueError('observation requires its own backing profile')
    extra = 'srvros.intel-backing=read-only ' if backing else ''
    if dma:
        extra += 'srvros.intel-dma=read-only '
    if shadow:
        extra += 'srvros.intel-lifetime=shadow '
    if window:
        extra += 'srvros.intel-cache=read-only srvros.intel-window=read-only '
    if handoff:
        extra += 'srvros.intel-handoff=qualify '
    if gt:
        extra += 'srvros.intel-gt-preflight=read-only '
    if firmware:
        extra += 'srvros.intel-firmware=read-only '
    if hda:
        extra += 'srvros.intel-hda=read-only '
    elif hda_owner or hda_lease or readers:
        mode = 'owner' if hda_owner else 'lease'
        extra += f'srvros.intel-hda={mode}-trial srvros.intel-hda-policy=cooperative-efi-v1 '
    if readers:
        extra += 'srvros.intel-readers=read-only '
    if wake:
        extra += 'srvros.intel-wake=trial '
    if engines:
        extra += 'srvros.intel-engines=read-only '
    if shutdown:
        extra += 'srvros.intel-shutdown=qualify '
    if blitter:
        extra += 'srvros.intel-blitter=retire '
    if completion_audit:
        extra += 'srvros.intel-completion=read-only '
    if takeover:
        extra += 'srvros.intel-takeover=preflight '
    if held_requester:
        extra += "srvros.intel-held-requester=read-only "
    if held_reset:
        extra += 'srvros.intel-bcs-reset=held-blitter-only '
    if prepare:
        extra += 'srvros.intel-engines-prepare=request-cancel '
    if requester:
        extra += 'srvros.intel-requester=read-only '
    if reset_ready:
        extra += 'srvros.intel-reset-ready=request-cancel '
    if bcs_reset:
        extra += 'srvros.intel-bcs-reset=blitter-only srvros.intel-shutdown=observe-disabled '
    command = (f'srvros.storage=ram srvros.workspace-volume={volume} srvros.desktop-release={release} '
               f'srvros.capture=intel-display {extra}srvros.capture-failure=reboot')
    if held_interval:
        command += ' srvros.intel-interval=read-only'
    if rehold:
        command += ' srvros.intel-rehold=request-cancel'
    if joint:
        command += ' srvros.intel-joint=hda-claim'
    if gpu_hold:
        command += ' srvros.intel-gpu-requester=hold'
    if ring_entry:
        command += ' srvros.intel-ring=entry-v1'
    boot = data['boot.log'].decode(errors='replace').splitlines()
    text = data['exit.log'].decode(errors='replace')
    lines = text.splitlines()
    for records, prefix in ((boot, 'cmdline: '), (lines, 'laptop-capture: boot options=')):
        if [line for line in records if line.startswith(prefix)] != [prefix + command]:
            raise ValueError('Air7,1 display command mismatch')
    proof = capture_result(text)
    if not proof:
        raise ValueError('missing Intel display observation')
    if proof['observation_complete'] and 'air71_layout' not in proof:
        raise ValueError('unexpected display subsystem for Air7,1')
    if backing:
        from intel_display_backing import backing_result
        result = backing_result(text)
        if not result:
            raise ValueError('missing Intel backing receipt')
        proof['backing'] = result
        proof['observation_complete'] = proof['observation_complete'] and result['observation_complete']
    if shadow:
        from intel_scanout_lifetime import lifetime_result
        lifetime = lifetime_result(text)
        if not lifetime or lifetime['kind'] != 'native':
            raise ValueError('missing native shadow lifetime receipt')
        proof['lifetime'] = lifetime
        proof['observation_complete'] = proof['observation_complete'] and lifetime['complete']
    if dma:
        from intel_dma_observe import dma_result
        observation = dma_result(text)
        if not observation:
            raise ValueError('missing DMA observation')
        proof['dma'] = observation
        proof['observation_complete'] = proof['observation_complete'] and observation['observation_complete']
    if window:
        from intel_cache import native_cache_result
        from intel_ggtt_window import native_window_result
        cache = native_cache_result(text)
        entries = native_window_result(text)
        if not cache or not entries:
            raise ValueError('missing cache or GGTT window observation')
        proof['cache'] = cache
        proof['window'] = entries
        proof['observation_complete'] = (proof['observation_complete'] and
                                         cache['native_observation_complete'] and
                                         entries['native_observation_complete'])
    if handoff:
        from intel_handoff import native_handoff_result
        exclusion = native_handoff_result(text)
        if not exclusion:
            raise ValueError('missing handoff receipt')
        if exclusion['summary']['snapshot']:
            expected = [0x8e201001 + 4096*i for i in range(16)]
            if not entries['native_observation_complete'] or entries['vectors'] != [expected, expected]:
                raise ValueError('unexpected Air7,1 handoff window')
        proof['handoff'] = exclusion
        proof['observation_complete'] = proof['observation_complete'] and exclusion['native_qualification_complete']
    elif any(line.startswith('intel-handoff-') for line in lines):
        raise ValueError('unexpected handoff receipt')
    if gt:
        from intel_gt_preflight import native_gt_result
        gt_observation = native_gt_result(text)
        if not gt_observation:
            raise ValueError('missing GT preflight receipt')
        proof['gt'] = gt_observation
        proof['observation_complete'] = proof['observation_complete'] and gt_observation['native_observation_complete']
    elif any(line.startswith('intel-gt-') for line in lines):
        raise ValueError('unexpected GT receipt')
    if firmware:
        from intel_gt_firmware import native_firmware_result
        fw = native_firmware_result(text)
        if not fw:
            raise ValueError('missing firmware receipt')
        if fw['summary']['acquired']:
            endpoint = gt_observation['summary']
            if (not gt_observation['native_observation_complete'] or endpoint['asls'] != 0x8ad03190 or
                    endpoint['swsci'] != 0x8000 or any(sample['requests'] != 0x10000 or sample['ack']
                                                       for sample in gt_observation['rows']['sample'])):
                raise ValueError('Air7,1 firmware prerequisite mismatch')
        proof['firmware'] = fw
        proof['observation_complete'] = proof['observation_complete'] and fw['native_observation_complete']
    elif any(line.startswith('intel-firmware-') for line in lines):
        raise ValueError('unexpected firmware receipt')
    if wake:
        from intel_gt_wake import native_wake_result, verify_wake_checkpoint
        lease = native_wake_result(text)
        if not lease or lease['summary']['v'] != (25 if ring_entry else 21 if gpu_hold else 20 if joint else 19 if rehold else 18 if held_interval else 17 if held_reset else 16 if held_requester else 15 if requester else 14 if prepare else 13 if takeover else 12 if bcs_reset else 8 if shutdown else 5 if reset_ready else 4 if completion_audit else 3 if blitter else 2 if engines else 1) or not lease['summary']['compiled']:
            raise ValueError('expected dedicated wake image')
        pre = data.get('session-a.log', b'').decode(errors='replace')
        verify_wake_checkpoint(pre, text, native=lease['native_wake_complete'])
        if lease['summary']['attempts']:
            endpoint = fw['summary']
            if (not proof['observation_complete'] or endpoint['base'] != 0x8ad01000 or
                    endpoint['length'] != 0x48000 or endpoint['type'] != 3 or
                    any(w['value'] != {5: 0x02000000, 6: 31}.get(w['index'], 0)
                        for w in fw['rows']['word'] if w['index'] >= 5)):
                raise ValueError('unexpected Air7,1 wake firmware')
        proof['wake'] = lease
        proof['observation_complete'] = proof['observation_complete'] and lease['native_wake_complete']
    elif any(line.startswith('intel-wake-') for line in lines):
        raise ValueError('unexpected wake receipt')
    if completion_audit:
        from intel_completion_audit import native_completion_result
        audit = native_completion_result(text)
        if not audit:
            raise ValueError('missing completion audit')
        reads = audit['summary']['reads']
        if ring_entry:
            from intel_ring_entry import native_entry_result, verify_entry_checkpoint
            entry = native_entry_result(text)
            if not entry:
                raise ValueError('missing state-aware ring entry')
            verify_entry_checkpoint(pre, text, native=lease['native_wake_complete'])
            reads += entry['summary']['bcs_reads'] + entry['post']['summary']['reads']
            proof['ring_entry'] = entry
            proof['observation_complete'] = proof['observation_complete'] and entry['native_complete']
        if takeover:
            from intel_takeover import native_takeover_result
            controls = native_takeover_result(text)
            if not controls:
                raise ValueError('missing takeover receipt')
            reads += controls['summary']['reads']
            proof['takeover'] = controls
            proof['observation_complete'] = proof['observation_complete'] and controls['native_observation_complete']
        if requester:
            from intel_requester import native_requester_result
            pci = native_requester_result(text)
            if not pci:
                raise ValueError('missing PCI requester receipt')
            reads += pci['summary']['reads']
            proof['requester'] = pci
            proof['observation_complete'] = proof['observation_complete'] and pci['native_complete']
        if prepare:
            if held_requester:
                if held_reset:
                    from intel_engine_held_reset import native_held_reset_result
                    stage = 'gpu-hold' if gpu_hold else 'joint' if joint else 'rehold' if rehold else 'held-interval' if held_interval else 'held-reset'
                    marker = f'init: deferred={stage}-preinit; terminal automatic capture, no user services'
                    for log in (pre, text):
                        if log.splitlines().count(marker) != 1 or 'init: started pid=' in log:
                            raise ValueError('held reset requires preinit isolation')
                    if 'intel-held-reset-' in pre or 'intel-admission:' in pre:
                        raise ValueError('late held reset checkpoint')
                    reset = native_held_reset_result(text)
                    if not reset or not reset['admission']:
                        raise ValueError('missing held reset or admission receipt')
                    if held_interval:
                        from intel_held_interval import native_held_interval_result, verify_interval_checkpoint
                        interval = native_held_interval_result(text)
                        if not interval:
                            raise ValueError('missing held interval receipt')
                        if rehold:
                            from intel_engine_rehold import native_rehold_result, verify_rehold_checkpoint
                            scope = native_rehold_result(text)
                            if not scope:
                                raise ValueError('missing rehold receipt')
                            verify_rehold_checkpoint(pre, text, native=lease['native_wake_complete'])
                            reads += scope['summary']['reads'] + scope['summary']['live_reads']
                            proof['rehold'] = scope
                            if joint:
                                from intel_joint import native_joint_result, verify_joint_checkpoint
                                pair = native_joint_result(text)
                                if not pair:
                                    raise ValueError('missing joint receipt')
                                verify_joint_checkpoint(pre, text, native=lease['native_wake_complete'])
                                closing = pair['claim']['final']
                                reads += closing['summary']['reads'] if closing else 0
                                proof['joint'] = pair
                                if gpu_hold:
                                    from intel_gpu_hold import native_gpu_hold_result, verify_gpu_hold_checkpoint
                                    gpu = native_gpu_hold_result(text)
                                    if not gpu:
                                        raise ValueError('missing GPU hold receipt')
                                    verify_gpu_hold_checkpoint(pre, text, native=lease['native_wake_complete'])
                                    reads += gpu['summary']['reads'] + gpu['summary']['admit_reads']
                                    proof['gpu_hold'] = gpu
                        else:
                            verify_interval_checkpoint(pre, text, native=lease['native_wake_complete'])
                        reads += interval['summary']['reads']
                        proof['held_interval'] = interval
                    reads += reset['summary']['reads']
                    proof['held_reset'] = reset
                    held = reset['requester']
                else:
                    from intel_held_requester import native_held_result
                    held = native_held_result(text)
                    if not held:
                        raise ValueError('missing held requester receipt')
                action = held['prepare']
                reads += held['summary']['reads']
                proof['held_requester'] = held
                complete = reset['native_complete'] if held_reset else held['native_complete']
                if held_interval:
                    complete = complete and interval['native_complete']
                if rehold:
                    complete = complete and scope['native_complete']
                if joint:
                    complete = complete and pair['native_complete']
                if gpu_hold:
                    complete = complete and gpu['native_complete']
            else:
                from workflow.prepare_gam import result as prepare_result
                observation = prepare_result(text)
                action = observation['prepare']
                proof['gam'] = observation['gam']
                complete = observation['complete']
            if not action or action['summary']['v'] != (3 if joint else 2 if held_reset else 1):
                raise ValueError('missing isolated prepare receipt')
            if not controls['quiescent_observed'] and action['summary']['attempts']:
                raise ValueError('preparation attempted with active engines')
            reads += action['summary']['reads'] + action['post']['summary']['reads']
            proof['prepare'] = action
            proof['observation_complete'] = proof['observation_complete'] and complete
        if bcs_reset:
            from intel_bcs_reset import native_bcs_result, verify_shutdown
            reset = native_bcs_result(text)
            if not reset:
                raise ValueError('missing BCS reset receipt')
            s = reset['summary']
            entry = verify_shutdown(text, s, reset['tables'], audit)
            reads += entry['summary']['reads']
            if reset['post']:
                reads += reset['post']['summary']['reads']
            if audit['summary']['enabled'] and any(s[k] for k in ('admitted', 'attempts', 'reset_attempts')):
                raise ValueError('BCS reset attempted with an enabled engine')
            proof['bcs_reset'] = reset
            proof['disabled_entry'] = entry
            proof['observation_complete'] = proof['observation_complete'] and reset['native_complete']
        if reads != lease['summary']['engine_reads']:
            raise ValueError('inconsistent completion audit reads')
        proof['completion'] = audit
        proof['observation_complete'] = proof['observation_complete'] and audit['native_observation_complete']
    elif any(line.startswith('intel-completion-') for line in lines):
        raise ValueError('unexpected completion receipt')
    if reset_ready:
        from intel_reset_ready import native_reset_ready_result
        ready = native_reset_ready_result(text)
        if not ready:
            raise ValueError('missing reset readiness receipt')
        if audit['summary']['enabled'] and any(ready['summary'][key] for key in
                                               ('borrowed', 'admitted', 'reads', 'attempts', 'writes')):
            raise ValueError('reset readiness touched an enabled engine')
        proof['reset_ready'] = ready
        proof['observation_complete'] = proof['observation_complete'] and ready['native_complete']
    elif any(line.startswith('intel-reset-ready-') for line in lines):
        raise ValueError('unexpected reset readiness receipt')
    if not ring_entry and any(line.startswith('intel-ring-entry-') for line in lines):
        raise ValueError('unexpected ring entry')
    if not gpu_hold and any(line.startswith('intel-gpu-hold-') for line in lines):
        raise ValueError('unexpected GPU hold receipt')
    if not joint and not ring_entry and any(line.startswith(('intel-joint-', 'intel-claim-')) for line in lines):
        raise ValueError('unexpected joint receipt')
    if not rehold and any(line.startswith('intel-rehold-') for line in lines):
        raise ValueError('unexpected rehold receipt')
    if not held_interval and any(line.startswith('intel-held-interval-') for line in lines):
        raise ValueError('unexpected held interval receipt')
    if not held_reset and any(line.startswith('intel-held-reset-') for line in lines):
        raise ValueError('unexpected held reset receipt')
    if not held_requester and any(line.startswith('intel-held-requester-') for line in lines):
        raise ValueError('unexpected held requester receipt')
    if held_requester and any(line.startswith('intel-gam-prepare:') for line in lines):
        raise ValueError('unexpected GAM receipt')
    if not requester and any(line.startswith('intel-requester-') for line in lines):
        raise ValueError('unexpected PCI requester receipt')
    if not prepare and any(line.startswith(('intel-prepare-', 'intel-gam-prepare:')) for line in lines):
        raise ValueError('unexpected engine preparation receipt')
    if not takeover and any(line.startswith('intel-takeover-') for line in lines):
        raise ValueError('unexpected takeover receipt')
    if not bcs_reset and any(line.startswith('intel-bcs-') for line in lines):
        raise ValueError('unexpected BCS reset receipt')
    if not shutdown and any(line.startswith('intel-shutdown-') for line in lines):
        raise ValueError('unexpected shutdown receipt')
    if engines and not completion_audit:
        from intel_engine_census import engine_result
        census = engine_result(text)
        extra_reads = 0
        if blitter:
            from intel_blitter import blitter_result
            bcs = blitter_result(text)
            if not bcs or bcs['summary']['v'] != 2:
                raise ValueError('missing blitter observation')
            extra_reads = bcs['summary']['reads']
            if shutdown:
                from intel_shutdown import native_shutdown_result
                guarded = native_shutdown_result(text)
                if not guarded:
                    raise ValueError('missing guarded blitter shutdown')
                extra_reads += guarded['post']['summary']['reads']
                proof['shutdown'] = guarded
                proof['observation_complete'] = proof['observation_complete'] and guarded['native_complete']
            proof['blitter'] = bcs
            proof['observation_complete'] = proof['observation_complete'] and bcs['complete']
        if not census or census['summary']['reads'] + extra_reads != lease['summary']['engine_reads']:
            raise ValueError('missing or inconsistent engine census')
        proof['engines'] = census
        proof['observation_complete'] = proof['observation_complete'] and census['observation_complete']
    elif any(line.startswith('intel-engine-') for line in lines):
        raise ValueError('unexpected engine receipt')
    if not blitter and any(line.startswith(('intel-blitter-', 'intel-reader-')) for line in lines):
        raise ValueError('unexpected blitter or reader receipt')
    if hda:
        from intel_display_hda import native_hda_result, verify_hda_checkpoint
        audio = native_hda_result(text, air71=True)
        if not audio:
            raise ValueError('missing display-HDA observation')
        verify_hda_checkpoint(data.get('session-a.log', b'').decode(errors='replace'), text)
        proof['hda'] = audio
        proof['observation_complete'] = proof['observation_complete'] and audio['native_observation_complete']
    elif hda_owner:
        from intel_hda_owner import native_owner_result, verify_owner_checkpoint
        audio = native_owner_result(text, air71=True)
        if not audio:
            raise ValueError('missing display-HDA owner trial')
        verify_owner_checkpoint(data.get('session-a.log', b'').decode(errors='replace'), text)
        proof['hda_owner'] = audio
        proof['observation_complete'] = proof['observation_complete'] and audio['native_trial_complete']
    elif readers:
        from intel_pinned_readers import native_reader_result, verify_reader_checkpoint
        audit = native_reader_result(text, air71=True)
        if not audit or not audit['lease']:
            raise ValueError('missing pinned reader audit or lease')
        verify_reader_checkpoint(data.get('session-a.log', b'').decode(errors='replace'), text)
        proof['readers'] = audit
        proof['observation_complete'] = proof['observation_complete'] and audit['native_trial_complete']
    elif hda_lease:
        from intel_hda_lease import native_lease_result, verify_lease_checkpoint
        audio = native_lease_result(text, air71=True)
        if not audio:
            raise ValueError('missing display-HDA lease trial')
        verify_lease_checkpoint(data.get('session-a.log', b'').decode(errors='replace'), text)
        proof['hda_lease'] = audio
        proof['observation_complete'] = proof['observation_complete'] and audio['native_trial_complete']
    elif any(line.startswith('intel-hda-') for line in lines):
        raise ValueError('unexpected HDA receipt')
    if not readers and any(line.startswith('intel-pinned-') for line in lines):
        raise ValueError('unexpected pinned reader receipt')
    completion = 'yes' if proof['observation_complete'] else 'NO'
    if [line for line in lines if line.startswith('laptop-capture: completed=')] != [
            'laptop-capture: completed=' + completion]:
        raise ValueError('inconsistent display completion')
    return proof


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log',type=Path,required=True)
    parser.add_argument('--output',type=Path)
    parser.add_argument('--pro121',action='store_true')
    parser.add_argument('--release')
    parser.add_argument('--require-gt',action='store_true')
    parser.add_argument('--require-shared',action='store_true')
    parser.add_argument('--require-classification',action='store_true')
    parser.add_argument('--require-port',action='store_true',help='require guarded Pro initialization with software BCS submissions blocked')
    parser.add_argument('--require-init',action='store_true',help='require guarded Pro firmware ring preservation')
    parser.add_argument('--require-blitter',action='store_true',help='require timed Pro blitter queue observations')
    parser.add_argument('--require-guards',action='store_true',help='require matched early and late Pro wake guard observations')
    parser.add_argument('--require-timeline',action='store_true',help='require matched Pro audit and quiet samples')
    parser.add_argument('--require-traffic',action='store_true',help='require both read-only Pro traffic samples')
    parser.add_argument('--require-retirement',action='store_true',help='require Pro reader and TLB observations, without ownership')
    parser.add_argument('--require-wake',action='store_true',help='require clean Pro wake release and both engine samples')
    parser.add_argument('--require-pair',action='store_true',help='require two Pro12,1 buffers and complete RAM-only mapping rollback')
    parser.add_argument('--require-page',action='store_true')
    parser.add_argument('--require-private',action='store_true')
    parser.add_argument('--require-cpu',action='store_true')
    parser.add_argument('--require-psr',action='store_true')
    parser.add_argument('--require-fences',action='store_true')
    parser.add_argument('--require-ggtt',action='store_true')
    args=parser.parse_args()
    if args.pro121 != bool(args.release) or ((args.require_ggtt or args.require_fences or args.require_psr or args.require_cpu or args.require_private or args.require_page or args.require_classification or args.require_shared or args.require_gt or args.require_pair or args.require_wake or args.require_retirement or args.require_traffic or args.require_timeline or args.require_guards or args.require_blitter or args.require_init or args.require_port) and not args.pro121):
        parser.error('use --pro121 with --release')
    text=args.log.read_text(errors='replace')
    try:
        result=pro121_session(text,args.release,args.require_ggtt,args.require_fences,args.require_psr,args.require_cpu,args.require_private,args.require_page,args.require_classification,args.require_shared,args.require_gt,args.require_pair,args.require_wake,args.require_retirement,args.require_traffic,args.require_timeline,args.require_guards,args.require_blitter,args.require_init,args.require_port) if args.pro121 else capture_result(text)
    except ValueError as error:
        parser.error(str(error))
    if result is None:parser.error('no Intel capture receipt')
    data=json.dumps(result,indent=2)+'\n'
    if args.output:args.output.write_text(data)
    else:print(data,end='')


if __name__=='__main__':main()
