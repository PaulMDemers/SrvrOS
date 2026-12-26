"""Decode only pointer-free EFI v2 route data. Indices expire at reboot."""
import re
import struct
import uuid

# POV2 image flags use separate status bytes for LoadedImage.FilePath and
# the full loaded-image device path protocol. Only index 4 supplies an ID.
PATH_STATUS = (None, 'null', 'empty', 'no-file-node', 'fv-file', 'zero-id',
               'duplicate-file', 'bad-file-size', 'malformed', 'bad-end',
               'multiple-instances', 'limit', 'protocol-absent', 'media-path',
               'vendor-node', 'memory-map', 'unpacked')

# Existing Air reference file IDs. A file ID is not a version or content hash.
KNOWN = {'0cb4e51b-a3ca-4afe-b5b6-cb387ed1aee3': 'Broadwell EG2',
         '4ddeafa4-f480-4b9d-889b-1e3ae6605bd6': 'Core EG2'}


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def marked_path(code):
    status, marks = code & 31, code & 224
    check(0 < status < len(PATH_STATUS), 'invalid path code')
    if status in (1, 12):
        check(not marks, 'marker on missing path')
    elif status == 2:
        check(marks in (0, 64), 'unexpected node in empty path')
    elif status == 16:
        check(marks & 128, 'missing unsupported node marker')
    elif status in (3, 13, 14, 15):
        check(not marks & 32, 'file marker without a file node')
    return status, [name for bit, name in ((32, 'file'), (64, 'end'), (128, 'other')) if marks & bit]


def bdf(n):
    check(0 <= n <= 0xffff, 'bad PCI address')
    return f'{n >> 8:02x}:{(n >> 3) & 31:02x}.{n & 7}'


def provider(methods):
    """One containing loaded image for all three entry points, or no attribution."""
    if len(methods) == 3 and len(set(methods)) == 1 and methods[0]:
        return methods[0]
    return None


def decode(log, agents, vm):
    lines = [line for line in log.splitlines() if line.startswith(
        ('pro121-media:', 'pro121-opens:', 'pro121-split:', 'pro121-platform:', 'pro121-wake-pair:', 'pro121-exit-profile:', 'pro121-connector:', 'pro121-eg2:', 'pro121-panel:', 'pro121-providers:', 'pro121-pci-only:', 'pro121-route-refused:', 'pro121-routes:', 'pro121-rid:', 'pro121-gop:', 'pro121-image:', 'pro121-link:'))]

    def row(prefix, keys):
        keys = keys.split()
        pat = 'pro121-' + prefix + ': ' + ' '.join(k+r'=(\d{1,10})' for k in keys)
        m = re.fullmatch(pat, lines.pop(0)) if lines else None
        check(m and max(map(int, m.groups())) <= 0xffffffff, 'invalid or missing ' + prefix)
        return dict(zip(keys, map(int, m.groups())))

    s = row('routes', 'version efi kernel outputs loaded images links grants')
    check(s['version'] == 2 and not s['grants'] and s['loaded'] <= 512
          and 0 < s['kernel'] <= 128 and s['efi'] == agents['summary']['checked']
          and 0 < s['outputs'] <= 4 and s['outputs'] == agents['summary']['gops']
          and s['images'] <= 16 and s['links'] <= 48, 'inconsistent route header')
    tables = {}
    for stage in ('efi', 'kernel'):
        table = tables[stage] = {}
        for _ in range(s[stage]):
            r = row('rid', stage + ' id cr' + (' drivers' if stage == 'efi' else ''))
            name = bdf(r.pop(stage))
            check(name not in table and r.get('drivers', 0) <= 128, 'duplicate or invalid ' + name)
            ident, cr = r['id'], r['cr']
            # Keep the raw readings. An EFI handle with no readable function
            # must not be counted as an additional responding PCI device.
            readable = (ident & 0xffff) not in (0, 0xffff)
            r.update(vendor_device=f'{ident & 0xffff:04x}:{ident >> 16:04x}' if readable else None,
                     pci_class=f'{cr >> 8:06x}' if readable and cr != 0xffffffff else None)
            table[name] = r
    efi, kernel = tables.values()
    for name, a in agents['functions'].items():
        p = a['pci']
        check(bool(p['present']) == (name in efi) and
              (not p['present'] or (p['id'], p['drivers']) == (efi[name]['id'], efi[name]['drivers'])),
              'agent mismatch ' + name)
    extra = sorted(efi.keys()-kernel.keys())
    missing = sorted(kernel.keys()-efi.keys())
    changed = sorted(k for k in efi.keys() & kernel.keys()
                     if any(efi[k][field] != kernel[k][field] for field in ('id', 'cr')))

    if lines and lines[0].startswith('pro121-pci-only:'):
        marker = row('pci-only', 'version attribution grants')
        check(marker == dict(version=1, attribution=0, grants=0) and
              not (lines or s['loaded'] or s['images'] or s['links']), 'invalid PCI inventory profile')
        return dict(efi_only=extra, kernel_only=missing, changed=changed, inventory=tables,
                    outputs=[], images={}, links=[], loaded_count=0, pci_only=True)

    profile = {}
    if lines and lines[0].startswith('pro121-providers:'):
        marker = row('providers', 'version device_paths eg2 grants errors0 errors1 errors2 errors3')
        errors = sum(marker.pop(f'errors{i}') << (32*i) for i in range(4))
        check(not (errors >> len(efi)), 'out of range PCI read error')
        for i, device in enumerate(efi.values()):
            failed = bool(errors & (1 << i))
            check(not failed or device['id'] == device['cr'] == 0xffffffff, 'contradictory PCI read status')
            device['id_read_failed'] = failed
        version = marker.pop('version')
        panel_mode = int(version >= 4)
        check(version in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10) and marker == dict(device_paths=panel_mode, eg2=panel_mode, grants=0), 'invalid provider profile')
        if version >= 2:
            profile['image_paths'] = True
        if version >= 4:
            check(s['loaded'] and s['outputs'] == 2, 'incomplete panel survey')
            profile['panel_survey'] = True
        if version >= 3:
            profile['node_markers'] = True
        profile['providers_only'] = True

    if not s['loaded']:
        failure = row('route-refused', 'stage item reason grants')
        stage, item, reason, grants = failure.values()
        phases = (None, 'loaded image', 'PCI path', 'GOP', 'GOP path', 'PCI binding', 'EG2')
        reasons = (None, 'missing image', 'invalid range', 'unsupported path', 'binding mismatch',
                   'link or image capacity', 'access denied', 'client lookup', 'missing GOP')
        limits = (0, 512, s['efi'], s['outputs'], s['outputs'], s['efi'], 16)
        check(not profile or stage in (1, 3, 5), 'unexpected provider stage')
        check(0 < stage < len(phases) and item <= limits[stage] and (item or stage in (1, 6))
              and 0 < reason < len(reasons) and not (lines or grants or s['images'] or s['links']),
              'invalid PCI-only observation')
        return dict(efi_only=extra, kernel_only=missing, changed=changed, inventory=tables,
                    outputs=[], images={}, links=[], loaded_count=0,
                    refusal=dict(code=[stage, item, reason], stage=phases[stage], item=item, reason=reasons[reason]), **profile)

    def ref(n):
        if not n:
            return None
        name = bdf(n-1)
        check(name in efi, 'unknown EFI parent')
        return name

    outputs = []
    for index in range(1, s['outputs']+1):
        r = row('gop', 'index flags nodes pci adr path handle entries modes managers query set blt')
        flags = r['flags']
        check(not profile or not r['nodes'], 'unexpected provider path')
        check(r['index'] == index and flags < 64 and r['nodes'] <= 63 and r['pci'] <= 256
              and bool(flags & 2) == bool(r['nodes']) and (r['nodes'] or
              not (flags & 24 or r['path'] or r['pci'])) and (not r['adr'] or flags & 8)
              and (not flags & 16 or r['path']) and (not flags & 4 or flags & 32)
              and r['managers'] <= r['entries'] <= 128 and r['modes'] <= 63
              and bool(r['modes'] & 56) == bool(r['managers']) and bool(r['entries']) == bool(r['modes']),
              'invalid GOP')
        r.update(parent='ambiguous' if r['path'] == 65537 else ref(r['path']),
                 direct=ref(r['handle']), console=bool(flags & 1), pro_framebuffer=bool(flags & 4),
                 method_image=provider([r['query'], r['set'], r['blt']]))
        outputs.append(r)

    images = {}
    for i in range(1, s['images']+1):
        r = row('image', 'index flags version a b c d')
        guid = uuid.UUID(bytes_le=struct.pack('<4I', *(r[k] for k in 'abcd')))
        flags = r['flags']
        paths = {}
        if profile.get('image_paths') and flags & 1:
            relative, full = (flags >> 8) & 255, (flags >> 16) & 255
            if profile.get('node_markers'):
                relative, paths['relative_markers'] = marked_path(relative)
                full, paths['full_markers'] = marked_path(full)
            check(0 < relative < len(PATH_STATUS) and relative != 12 and 0 < full < len(PATH_STATUS)
                  and bool(guid.int) == (4 in (relative, full)), 'inconsistent image path evidence')
            paths.update(relative_path=PATH_STATUS[relative], full_path=PATH_STATUS[full])
            flags &= ~0xffff00
        check(r['index'] == i and flags < 8 and (flags & 1 or not guid.int)
              and (flags & 2 or not (r['version'] or flags & 4)), 'invalid image')
        images[i] = dict(loaded=bool(flags & 1), binding=bool(flags & 2), version=r['version'],
                         differing_versions=bool(flags & 4), file=str(guid) if guid.int else None,
                         air_reference=KNOWN.get(str(guid)), **paths)
    for o in outputs:
        for k in ('query', 'set', 'blt'):
            check(not o[k] or (o[k] in images and images[o[k]]['loaded']), 'bad method image')

    links = []
    for _ in range(s['links']):
        r = row('link', 'output kind rid image mode')
        kind, out, mode = r['kind'], r['output'], r['mode']
        check(not profile or kind in (1, 2), 'unexpected provider protocol')
        check(1 <= kind <= 4 and out <= len(outputs) and r['image'] in images
              and mode in (8, 16, 32, 48), 'bad link')
        r['parent'] = ref(r['rid'])
        if kind in (2, 4):
            check(out and not r['rid'], 'bad GOP or device-path consumer')
        else:
            check((kind == 3 or r['rid']) and (not out or mode == 8)
                  and not (kind == 1 and mode == 8 and not out), 'bad controller link')
        r['protocol'] = ('PCI I/O', 'GOP', 'EG2', 'DevicePath')[kind-1]
        links.append(r)
    if profile.get('panel_survey'):
        eg2 = row('eg2', 'synthetic gpu core output entries drivers children child same_agent')
        panel = row('panel', 'instances instance gpu_nodes child_nodes output_nodes backlight connector passes grants')
        check(eg2['synthetic'] == int(vm) and len(outputs) == 2 and eg2['output'] in (1, 2)
              and eg2['drivers'] == 1 and 1 <= eg2['child'] <= eg2['children'] <= 16
              and eg2['children'] < eg2['entries'] <= 128 and eg2['same_agent'] <= 1
              and 1 <= panel['instance'] <= panel['instances'] <= 128
              and 0 < panel['gpu_nodes'] < panel['child_nodes'] < panel['output_nodes'] <= 63
              and panel['backlight'] <= 1 and panel['connector'] <= 1
              and panel['passes'] == 2 and not panel['grants'], 'invalid panel observation')
        output = outputs[eg2['output'] - 1]
        owners = [l['image'] for l in links if l['kind'] == 1 and l['rid'] == 17 and l['mode'] == 16]
        check(owners == [eg2['gpu']] and images[eg2['gpu']]['binding'] and images[eg2['gpu']]['loaded']
              and not images[eg2['gpu']]['differing_versions'] and not output['console']
              and sum(o['console'] for o in outputs) == 1 and output['method_image'] == eg2['core']
              and all(o['method_image'] for o in outputs), 'inconsistent EG2 provider references')
        if not vm:
            check(all(o['pro_framebuffer'] for o in outputs)
                  and images[eg2['gpu']]['air_reference'] == 'Broadwell EG2'
                  and images[eg2['core']]['air_reference'] == 'Core EG2', 'unexpected Pro display stack')
        profile.update(eg2=eg2, panel=panel)
        if version >= 5:
            c = row('connector', 'entries drivers children output_child output_same_agent '
                    'child_binding child_image driver_image same_private same_child grants')
            check(panel['connector'] == 1 and c['drivers'] == 1 and c['children'] < c['entries'] <= 128
                  and c['output_same_agent'] <= c['output_child'] <= min(1, c['children'])
                  and max(c['same_private'], c['same_child'], c['child_binding']) <= 1
                  and all(i in images and images[i]['loaded'] for i in (c['child_image'], c['driver_image']))
                  and not c['grants'], 'invalid connector observation')
            check(c['same_child'] + c['same_private'] + eg2['same_agent'] != 2
                  and (not c['same_private'] or c['driver_image'] == eg2['core'])
                  and (not c['same_child'] or c['child_binding'] and c['child_image'] == c['driver_image'])
                  and (not eg2['same_agent'] or c['child_binding'] and c['child_image'] == eg2['core']),
                  'inconsistent connector bindings')
            profile['connector'] = c
        if version >= 6:
            f = row('exit-profile', 'platform panel_gate aux_gate event_set suppressed stops passes grants')
            gates = {0: (1, 0), 0x162b0000: (1, 0), 0x162b0002: (1, 1),
                     0x162b0004: (0, 0), 0x162b0008: (0, 0)}
            check(gates.get(f['platform']) == (f['panel_gate'], f['aux_gate'])
                  and f['event_set'] <= 1 and f['suppressed'] <= 1 and f['stops'] == 3
                  and f['passes'] == 2 and not f['grants'], 'invalid graphics exit profile')
            if not vm:
                check(c['driver_image'] == eg2['core'] and c['child_image'] == eg2['gpu']
                      and not (c['same_private'] or c['same_child'] or eg2['same_agent'])
                      and c['child_binding'] and c['output_child'] and c['output_same_agent'],
                      'changed Pro firmware bindings')
            profile['exit_profile'] = f
        if version >= 7:
            w = row('wake-pair', 'efi_command efi_request efi_ack efi_passes '
                    'kernel_command kernel_request kernel_ack kernel_passes grants')
            check(w['efi_command'] == w['kernel_command'] == 7
                  and (vm or agents['functions']['00:02.0']['pci']['command'] == 7)
                  and w['efi_passes'] == w['kernel_passes'] == 2 and not w['grants']
                  and max(w.values()) < 0xffffffff, 'invalid wake readback')
            profile['wake_pair'] = w
        if version >= 8:
            p = row('platform', 'matched marker guarded gate bar slot passes grants')
            if p['matched']:
                check(p['matched'] == 1 and p['passes'] == 2 and p['bar'] <= 2 and not p['grants']
                      and max(p[k] for k in ('marker', 'guarded', 'gate', 'slot')) <= 1,
                      'invalid platform image state')
            else:
                check(not any(p.values()), 'unmatched platform with stale fields')
            profile['platform_driver'] = p
        if version >= 9:
            name, ident, cr = ('00:1f.2', 0x29228086, 0x01060102) if vm else ('04:00.0', 0xa801144d, 0x01060101)
            check(all(name in table and (table[name]['id'], table[name]['cr']) == (ident, cr)
                      for table in (efi, kernel)) and efi[name]['drivers'] == 1, 'SSD identity changed')
            check(links and links[-1]['parent'] == name and links[-1]['kind'] == 1
                  and links[-1]['mode'] in (16, 48) and links[-1]['image'] == len(images)
                  and all(l['parent'] != name and l['image'] != len(images) for l in links[:-1])
                  and len(images) not in (c['driver_image'], c['child_image'])
                  and all(len(images) not in (o['query'], o['set'], o['blt']) for o in outputs),
                  'SSD driver association missing or shared')
            driver = images[len(images)]
            matched = driver['file'] == '95af7e4d-c45d-47ff-aeb2-d9bc13466b3f'
            check(driver['loaded'] and driver['binding'] and driver['file']
                  and not driver['differing_versions'] and
                  (not matched or (not vm and driver['version'] == 0xfffffff0)), 'SSD binding mismatch')
            profile['storage_driver'] = dict(controller=name, image=len(images), file=driver['file'],
                                             version=driver['version'], candidate=matched, grants=0)
        if version == 10:
            m = row('media', 'scanned media descendants disk fs info paired passes grants')
            o = row('opens', 'block disk fs other drivers children exclusive shared agents anonymous')
            check(m['passes'] == 2 and not m['grants'] and m['scanned'] <= 64
                  and m['descendants'] + 1 == m['media'] <= min(32, m['scanned'])
                  and max(m[k] for k in ('disk', 'fs', 'info', 'paired')) <= m['media'],
                  'invalid SSD device paths')
            n = sum(o[k] for k in ('block', 'disk', 'fs', 'other'))
            check(n <= 512 and o['block'] <= 128*m['media'] and o['disk'] <= 128*m['disk']
                  and o['fs'] <= 128*m['fs']
                  and n == sum(o[k] for k in ('drivers', 'children', 'exclusive', 'shared'))
                  and o['anonymous'] <= o['shared'] and o['agents'] + o['anonymous'] <= n
                  and bool(o['agents']) == (n > o['anonymous']), 'invalid SSD clients')
            sub = row('split', 'interfaces entries drivers anonymous')
            rest = o['drivers'] - sub['drivers'] + o['anonymous'] - sub['anonymous']
            check(m['paired'] <= sub['interfaces'] <= m['media']
                  and sub['entries'] <= min(o['other'], 128*sub['interfaces'])
                  and sub['drivers'] <= o['drivers'] and sub['anonymous'] <= o['anonymous']
                  and sub['drivers'] + sub['anonymous'] <= sub['entries'] and rest <= n - sub['entries'],
                  'invalid split I/O protocol subset')
            profile.update(media=m, media_opens=o, split_io=sub)
    check(not lines, 'unexpected route records')
    for name, a in agents['functions'].items():
        check(a['pci']['drivers'] == sum(l['kind'] == 1 and l['parent'] == name and bool(l['mode'] & 16)
                                        for l in links), 'PCI manager count')
    for o in outputs:
        check(o['managers'] == sum(l['output'] == o['index'] and l['kind'] == 2 for l in links),
              'GOP manager count')
        # A console splitter can forward to a controller-backed output.
        # Keep the method provider, controller manager and clients distinct.
        parents = {o['direct'], o['parent']} - {None, 'ambiguous'}
        parents.update(l['parent'] for l in links if l['kind'] == 1 and l['output'] == o['index'])
        o['controller_candidates'] = sorted(parents)
        o['controller_drivers'] = sorted({l['image'] for l in links if l['kind'] == 1
                                          and l['parent'] in parents and l['mode'] & 16})
        o['gop_clients'] = sorted({l['image'] for l in links
                                   if l['kind'] == 2 and l['output'] == o['index']})
    if vm and profile:
        check(len(outputs) == 2 and all(o['method_image'] and images[o['method_image']]['file'] for o in outputs)
              and len({o['method_image'] for o in outputs}) == 2 and sum(o['console'] for o in outputs) == 1
              and any('00:02.0' in o['controller_candidates'] and o['method_image'] in o['controller_drivers']
                      and o['gop_clients'] and o['method_image'] not in o['gop_clients'] for o in outputs),
              'VM did not separate method providers, the PCI driver and GOP clients')
    elif vm:
        check(any(o['parent'] == '00:02.0' and o['method_image'] for o in outputs),
              'VM did not exercise graphics path and image resolution')
    return dict(efi_only=extra, kernel_only=missing, changed=changed, inventory=tables,
                outputs=outputs, images={str(k): v for k, v in images.items()}, links=links, loaded_count=s['loaded'], **profile)
