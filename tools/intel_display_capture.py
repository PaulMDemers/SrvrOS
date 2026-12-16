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


def capture_result(text):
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
        subsystem = ids[0]['subsystem']
        if subsystem == 0x011a106b:
            options = {line.removeprefix('laptop-capture: boot options=') for line in text.splitlines()
                       if line.startswith('laptop-capture: boot options=')}
            if len(options) != 1:
                raise ValueError('Air7,1 requires one diagnostic command')
            option = options.pop()
            if option.endswith((' srvros.intel-ring=gt-bootstrap-handoff-v1', ' srvros.intel-ring=gt-bootstrap-wake-check-v1',
                                ' srvros.intel-ring=gt-bootstrap-ring-check-v1')):
                from hardware_boot import AIR_OBSERVER, AIR_WAKE_CHECK, AIR_RING_CHECK, limine_config
                ids_match = re.match(r'srvros\.storage=ram srvros\.workspace-volume=([0-9a-f]{8}) '
                                     r'srvros\.desktop-release=([0-9a-f]{16}) ', option)
                if not ids_match:
                    raise ValueError('missing EFI observer identity')
                volume, release = ids_match.groups()
                prefix = (AIR_RING_CHECK if option.endswith('gt-bootstrap-ring-check-v1') else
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
        for key, value in {'id':0x16268086,'class_rev':0x03000009,'pch':0x9cc38086,'firmware':1,'safe':1,'power_valid':1}.items():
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
    if observed and subsystem == 0x011a106b:
        result['air71_layout'] = air71_layout(rows)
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
    args=parser.parse_args()
    result=capture_result(args.log.read_text(errors='replace'))
    if result is None:parser.error('no Intel capture receipt')
    data=json.dumps(result,indent=2)+'\n'
    if args.output:args.output.write_text(data)
    else:print(data,end='')


if __name__=='__main__':main()
