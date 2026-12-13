"""Exact receipt for the Air's pre-driver peer remapping trial."""
import re

from air_efi_trace import validate_peer_lifetime
from intel_edp_baseline import GRAPHICS_DRAIN_HEX, GRAPHICS_DRAIN_SCHEMA, graphics_drain_result
from intel_gt_bootstrap import fields


PROFILE = 'intel-edp-peer-dma-v1'
PREFLIGHT_PROFILE = 'intel-edp-peer-preflight-v1'
IDENTITY_PROFILE = 'intel-edp-peer-identity-v1'
SCANOUT_PROFILE = 'intel-edp-peer-scanout-v1'
GRAPHICS_DRAIN_PROFILE = 'intel-edp-peer-gfx-drain-v1'
RC6_PROFILE = 'intel-edp-peer-rc6-v1'
DISPLAY_BARS_PROFILE = 'intel-edp-peer-display-bars-v1'
BARS_DRAIN_PROFILE = 'intel-edp-peer-bars-drain-v1'
IO_DECODE_PROFILE = 'intel-edp-peer-io-decode-v1'
COLOR_PROFILE = 'intel-edp-peer-color-v1'
COLOR_ROW = 'intel-peer-color:'
COLOR_WINDOW = 'intel-peer-color-window:'
ORDER_PROFILE = 'intel-edp-peer-order-v1'
ORDER_ROW = 'intel-peer-order:'
MASK_PROFILE = 'intel-edp-peer-mask-v1'
MASK_ROW = 'intel-peer-mask:'
SIGNALS_PROFILE = 'intel-edp-peer-signals-v1'
SIGNALS_ROW = 'intel-peer-signals:'
TRACE_PROFILE = 'intel-edp-peer-trace-v1'
TRACE_ROW = 'intel-peer-trace:'
WATCH_PROFILE = 'intel-edp-peer-watch-v1'
WATCH_ROW = 'intel-peer-watch:'
OWNER_PROFILE = 'intel-edp-peer-owner-v1'
OWNER_ROW = 'intel-peer-owner:'
BAR_PROFILE = 'intel-edp-peer-bar-v1'
BAR_ROW = 'intel-peer-bar:'
PLAN_PROFILE = 'intel-edp-peer-plan-v1'
PLAN_ROW = 'intel-peer-plan:'
SHADOW_PROFILE = 'intel-edp-peer-shadow-v1'
SHADOW_ROW = 'intel-peer-shadow:'
ROUTE_PROFILE = 'intel-edp-peer-route-v1'
ROUTE_ROW = 'intel-peer-route:'
RETIRE_PROFILE = 'intel-edp-peer-retire-v1'
MEMORY_ROW = 'intel-peer-memory:'
ISOLATE_PROFILE = 'intel-edp-peer-isolate-v1'
ISOLATE_ROW = 'intel-peer-isolate:'
SPLIT_PROFILE = 'intel-edp-peer-split-v1'
SPLIT_ROW = 'intel-peer-split:'
MAILBOX_PROFILE = 'intel-edp-peer-mailbox-v1'
MAILBOX_ROW = 'intel-peer-mailbox:'
ALIAS_ROW = 'intel-peer-alias:'
PROXY_PROFILE = 'intel-edp-peer-proxy-v1'
PROXY_ROW = 'intel-peer-proxy:'
SURFACE_PROFILE = 'intel-edp-peer-surface-v1'
SURFACE_ROW = 'intel-peer-surface:'
FENCED_PROFILE = 'intel-edp-peer-fenced-drain-v1'
FENCED_ROW = 'intel-peer-fenced:'
FRAME_PROFILE = 'intel-edp-peer-frame-v1'
FRESH_RANGE_PROFILE = 'intel-edp-peer-fresh-range-v1'
UPPER_DRAIN_PROFILE = 'intel-edp-peer-upper-drain-v1'
VERSION = 1
ROW = 'intel-peer-boot:'
XHCI_ROW = 'intel-peer-xhci:'
INVENTORY_ROW = 'intel-peer-inventory:'
TABLE_ROW = 'intel-peer-table:'
PCI_ROW = 'intel-peer-pci:'
IDENTITY_ROW = 'intel-peer-identity:'
EFI_PREPARATION_ROW = 'intel-peer-efi-preparation:'
EFI_TRANSITION_ROW = 'intel-peer-efi-transition:'
EFI_GRAPHICS_ROW = 'intel-peer-efi-graphics:'
EFI_LIFETIME_ROW = 'intel-peer-efi-lifetime:'
EFI_CLONE_ROW = 'intel-peer-efi-clone:'
SWITCH_ROW = 'intel-peer-switch:'
SCANOUT_ROW = 'intel-peer-scanout:'
DISPLAY_BARS_ROW = 'intel-peer-display-bars:'
FRAME_ROW = 'intel-peer-frame:'
FRAME_DIGEST = 0xf71421456a483ba5
FRESH_RANGE_ROW = 'intel-peer-fresh-range:'
TILED_RANGE_ROW = 'intel-peer-tiled-range:'
GRAPHICS_DRAIN_ROW = 'intel-peer-graphics-drain:'
GRAPHICS_SCOPE_ROW = 'intel-peer-graphics-scope:'
JOINED_ROW = 'intel-peer-joined:'
IO_DECODE_ROW = 'intel-peer-io-decode:'
PCH_SMI_ROW = 'intel-peer-pch-smi:'
RC6_ROW = 'intel-peer-rc6:'
IDENTITY_PREFLIGHT = 12
IDENTITY_COMPLETE = 13
IDENTITY_ARENA_BYTES = 16 * 4096
SCANOUT_PAGES = 1484
APERTURE_PAGES = 65536
GGTT_PAGES = 1048576
FRESH_FIRST = 0xffa00000 // 4096
TILED_FIRST = 0x01080000 // 4096
HEX = ('stopped', 'root', 'table', 'before', 'after', 'xhci_cmd', 'xhci_status', 'xhci_legacy')
KEYS = ('v stage complete retained acquired released pci_state pci_writes stopped remap_state remap_stage '
        'remap_writes proof_checks root table begin end before after xhci_cmd xhci_status xhci_legacy '
        'alias_reason ggtt_writes').split()
XHCI_HEX = ('id', 'bar_lo', 'bar_hi', 'pci_command', 'cap', 'hcs', 'hcc', 'ext')
XHCI_KEYS = ('v', 'step', *XHCI_HEX, 'mtrr', 'pat', 'effective')


def alias_diagnosis(rows, lines):
    """Decode a refusal and two independent scans, without crediting ownership."""
    offsets = [line for line in lines if line.startswith('hhdm offset:')]
    if len(rows) != 7 or len(offsets) != 1 or not re.fullmatch(r'hhdm offset: 0x[0-9a-f]{16}', offsets[0]):
        raise ValueError('Missing CPU mapping observations or direct-map offset')
    offset = int(offsets[0].split()[-1], 16)
    if offset < 0xffff800000000000 or offset & 4095:
        raise ValueError('Invalid direct-map offset')
    keys = ('v', 'slot', 'valid', 'hits', 'level', 'va', 'pa', 'bytes', 'entry', 'rw', 'user', 'nx')
    suffix = ' authority=none'
    observations = []
    for i, line in enumerate(rows):
        if not line.endswith(suffix):
            raise ValueError('Unexpected CPU alias authority')
        row = fields(line.removesuffix(suffix), ALIAS_ROW, keys, ('va', 'pa', 'entry'))
        observations.append(row)
        slot, valid, hits, level, va, pa, size, entry, rw, user, nx = (row[k] for k in keys[1:])
        if (slot != i or valid > 1 or hits > 256 * 512 or (not i and (not valid or hits))
                or (i and not valid and hits) or (i not in (0, 1, 4) and valid and not observations[i-1]['valid'])):
            raise ValueError('Invalid CPU mapping scan order or count')
        if i and not hits:
            if any(row[k] for k in keys[4:]):
                raise ValueError('Unexpected leaf for empty or interrupted scan')
            continue
        if (level not in (2, 3, 4) or size != 1 << (12 + 9 * (4-level)) or (va | pa) & (size-1)
                or (1 << 47) <= va < 0xffff800000000000 or pa + size > 1 << 39
                or entry & ~((1 << 63) | ((1 << 39)-1)) or not entry & 1
                or (level < 4 and not entry & 128) or (entry & ((1 << 39)-1) & ~(size-1)) != pa
                or entry & (size-1) & ~0x1fff or max(rw, user, nx) > 1
                or (rw and not entry & 2) or (user and not entry & 4) or (entry >> 63 and not nx)):
            raise ValueError('Invalid CPU leaf geometry or effective permission')
        row['pat_index'] = ((entry >> 3) & 3) | (((entry >> (7 if level == 4 else 12)) & 1) << 2)
        row['direct_map'] = va == offset + pa
        if i:
            page = 0x8ad03000 + ((i-1) % 3) * 4096
            if not pa <= page < pa + size:
                raise ValueError('CPU leaf does not cover the requested mailbox page')
            row['page_va'] = va + page - pa
    first, before, after = observations[0], observations[1:4], observations[4:]
    complete = all(row['valid'] for row in observations)
    return dict(refusal=first, before=before, after=after, scans_complete=complete,
                overlaps_mailbox=first['pa'] < 0x8ad06000 and first['pa'] + first['bytes'] > 0x8ad03000,
                same_first_leaves=complete and all(
                    all(a[k] == b[k] for k in ('hits', 'va', 'pa', 'bytes', 'rw', 'user', 'nx'))
                    and not (a['entry'] ^ b['entry']) & ~0x60 for a, b in zip(before, after)))


def fenced_identity(arena, private, *, proxy=False, mailbox=False):
    """Reconstruct the Air-only VT-d table from its two RAM addresses."""
    holes = [(0x8b800000, 0x90000000), (0xb0000000, 0xc1000000), (0xfee00000, 0xfef00000)]
    if mailbox:
        holes.extend([(0x8ad03000, 0x8ad06000), (0xfed1d000, 0xfed1e000), (0xfed90000, 0xfed92000)])
    if proxy or mailbox:
        holes.append((0xc1610000, 0xc1614000))
    for start, size in ((arena, IDENTITY_ARENA_BYTES), (private, SCANOUT_PAGES * 4096)):
        if not start or start & 4095 or start + size > 1 << 32 or any(
                start < hi and lo < start + size for lo, hi in holes):
            raise ValueError('Overlapping or invalid private extent')
        holes.append((start, start + size))

    root, shared, bus0, pml4 = [[0] * 512 for _ in range(4)]
    tables = [root, shared, bus0, pml4]
    for i in range(0, 512, 2):
        root[i] = arena + (4096 if i else 8192) + 1
        shared[i:i + 2] = [arena + 12288 + 1, 0x102]
    bus0[:] = shared
    bus0[32:34] = [0, 0]  # 00:02.0 is routed independently.
    pml4[0] = arena + 16384 + 3

    def populate(base, size):
        page = [0] * 512
        tables.append(page)
        for i in range(512):
            start = base + i * size
            end = start + size
            if any(lo <= start and end <= hi for lo, hi in holes):
                continue
            if any(lo < end and start < hi for lo, hi in holes):
                page[i] = arena + len(tables) * 4096 + 3
                populate(start, size // 512)
            else:
                page[i] = start | (3 if size == 4096 else 0x83)

    populate(0, 1 << 30)
    digest = 14695981039346656037
    for page in tables:
        for word in page:
            digest = ((digest ^ word) * 1099511628211) & 0xffffffffffffffff
    return len(tables), digest


def recipe(command, *, preflight=False, identity_live=False, scanout=False, graphics=False, rc6=False,
           display_bars=False, close_io=False, fresh_range=False, upper_drain=False, private_frame=False, fenced_drain=False, surface=False, proxy=False, mailbox=False, split=False, isolate=False, retire=False, route=False, shadow=False, plan=False, bar=False, owner=False, watch=False, trace=False, signals=False, mask=False, order=False, color=False):
    mode = ('peer-color' if color else 'peer-order' if order else 'peer-mask' if mask else 'peer-signals' if signals else 'peer-trace' if trace else 'peer-watch' if watch else 'peer-owner' if owner else 'peer-bar' if bar else 'peer-plan' if plan else 'peer-shadow' if shadow else 'peer-route' if route else 'peer-retire' if retire else 'peer-isolate' if isolate else 'peer-split' if split else 'peer-mailbox' if mailbox else 'peer-proxy' if proxy else 'peer-surface' if surface else 'peer-fenced-drain' if fenced_drain else 'peer-frame' if private_frame else 'peer-upper-drain' if upper_drain else 'peer-fresh-range' if fresh_range else
            'peer-io-decode' if close_io else
            'peer-bars-drain' if display_bars and graphics else
            'peer-display-bars' if display_bars else 'peer-rc6' if rc6 else
            'peer-gfx-drain' if graphics else 'peer-scanout' if scanout else 'peer-identity' if identity_live
            else 'peer-preflight' if preflight else 'peer-dma')
    match = re.fullmatch(
        r'srvros.storage=ram srvros.workspace-volume=([0-9a-f]{8}) '
        r'srvros.desktop-release=([0-9a-f]{16}) srvros.capture=intel-display '
        r'srvros.intel-backing=read-only srvros.intel-cache=read-only '
        rf'srvros.intel-edp-baseline=on srvros.intel-edp-handoff={mode} srvros.capture-failure=reboot', command)
    if not match:
        raise ValueError('Invalid pre-driver peer DMA recipe')
    return dict(volume=match[1], release=match[2])


def split_result(text, native):
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(SPLIT_ROW)]
    suffix = ' authority=none'
    if len(rows) != 1 or not rows[0].endswith(suffix) or any(
            line.startswith('intel-peer-') and not line.startswith((SPLIT_ROW, 'intel-peer-boot: '))
            or line.startswith(ROW + ' v=') for line in lines):
        raise ValueError('Missing, mixed or duplicate CPU split receipt')
    keys = ('v done retained step table original restored invlpg neighbors absent returned guard epoch '
            'reason nvs routes stable wireless before after arena private pages digest released pci remap switch ggtt').split()
    r = fields(rows[0].removesuffix(suffix), SPLIT_ROW, keys,
               ('table', 'original', 'restored', 'before', 'after', 'arena', 'private', 'digest'))
    done, step = r['done'], r['step']
    if (done > 1 or r['retained'] or step not in (0, 1, 2, 7)
            or any(r[k] for k in ('pci', 'remap', 'switch', 'ggtt'))
            or max(r[k] for k in ('stable', 'nvs', 'released')) > 1
            or r['wireless'] > 2 or r['guard'] not in (0, 3)
            or bool(r['guard']) != bool(r['epoch']) or r['pages'] > 16
            or (not native and any(r[k] for k in keys[1:]))
            or (not step and (r['table'] or r['original']))
            or (step and (r['table'] != r['arena'] + 15 * 4096 or not r['released'] or not r['nvs']
                           or r['pages'] >= 16 or not r['routes'] or not r['wireless']
                           or fenced_identity(r['arena'], r['private'], mailbox=True) != (r['pages'], r['digest'])))
            or (step != 7 and any(r[k] for k in ('guard', 'invlpg', 'neighbors', 'absent', 'returned', 'restored', 'done')))
            or (step == 7 and (r['original'] != 0x8ac000a3 or r['restored'] not in (0x8ac000a3, 0x8ac000e3)
                               or r['invlpg'] != 1030 or r['neighbors'] != 509 or r['returned'] != 512
                               or r['absent'] != 2))
            or (done and (r['guard'] != 3 or r['reason'] or not r['stable'] or r['routes'] != 5
                          or r['wireless'] != 2 or not r['before'] or r['before'] != r['after']))):
        raise ValueError('Invalid CPU split lifetime or restoration')
    marker = 'laptop-capture: completed=' + ('yes' if done else 'NO')
    if [line for line in lines if line.startswith('laptop-capture: completed=')] != [marker]:
        raise ValueError('Split and capture completion differ')
    return dict(version=VERSION, complete=bool(done), diagnostic_complete=bool(done), native_complete=False,
                retained=False, peer_boot=dict(split=r))


def first_failure(line, monitor, lease, points, proxy, drain, *, mask=False):
    suffix = ' authority=none'
    if not line.endswith(suffix):
        raise ValueError('Unexpected monitor trace authority')
    keys = 'v phase sample step reg valid expected observed at'.split()
    row = fields(line.removesuffix(suffix), TRACE_ROW, keys, ('reg','expected','observed'))
    if monitor['fault'] != 16:
        if any(row[k] for k in keys[1:]):
            raise ValueError('Spurious monitor trace')
        return row
    if len(points) != 3 or not 1 <= row['step'] <= 5:
        raise ValueError('Missing failing monitor operation')
    name, reg, expected = (
        ('forcewake request', 0xa188, 0 if mask else 0x10000),
        ('forcewake acknowledgement', 0x130044, 0),
        ('GT core status', 0x138060, points[2]['core1']),
        ('RC6 residency', 0x138108, points[2]['residency']),
        ('boot CPU SMI count', 0x34, proxy['smi']),
    )[row['step']-1]
    if (lease['phase'] != 6 or row['phase'] != lease['failed']
            or row['sample'] != monitor['checks']+1 or not monitor['rounds']
            or not lease['begin'] <= monitor['begin'] <= row['at'] <= drain['end']
            or row['reg'] != reg or row['expected'] != expected
            or row['valid'] > 1 or row['observed'] >= 1 << 32
            or (row['valid'] and row['observed'] == expected)
            or (mask and row['step'] == 1 and row['valid'] and not row['observed'] & 0xffff)
            or (not row['valid'] and (row['observed'] or row['step'] == 5))):
        raise ValueError('Inconsistent first monitor failure')
    return dict(row, operation=name, reason='mismatch' if row['valid'] else 'read unavailable')


def color_result(lines, enabled):
    rows = [line for line in lines if line.startswith((COLOR_ROW, COLOR_WINDOW))]
    if not enabled:
        if rows:
            raise ValueError('Unexpected inherited framebuffer capture')
        return None
    if not rows or not rows[-1].startswith(COLOR_ROW):
        raise ValueError('Missing color summary')
    summary = fields(rows[-1], COLOR_ROW,
                     'v windows rgb complete retained alternate_writes ggtt_writes'.split(), ('rgb',))
    count = summary['windows']
    if (count > 5 or len(rows) != count + 1 or summary['rgb'] != 0x306090
            or summary['alternate_writes'] or summary['ggtt_writes'] or summary['retained'] > 1
            or summary['complete'] != int(count == 5 and not summary['retained'])):
        raise ValueError('Invalid color capture lifetime')
    windows = []
    for i, line in enumerate(rows[:-1]):
        w = fields(line, COLOR_WINDOW, 'v index first last crc2 crc3 backing'.split(),
                   ('crc2', 'crc3', 'backing'))
        if (w['index'] != i or not w['backing'] or max(w['first'], w['last']) >= 1 << 32
                or not 3 <= (w['last'] - w['first']) % (1 << 32) <= 6
                or not 0 < w['crc2'] == w['crc3'] < 0xffffffff
                or (i and (w['backing'] != windows[0]['backing'] or
                           not 0 < (w['first'] - windows[-1]['last']) % (1 << 32) < 1 << 31))
                or (i == 1 and w['crc3'] == windows[0]['crc3'])
                or (i >= 2 and w['crc3'] != windows[i % 2]['crc3'])):
            raise ValueError('Unstable Pipe A color calibration')
        windows.append(w)
    summary['samples'] = windows
    if summary['complete']:
        summary['reference_crc'] = windows[1]['crc3']
    return summary


def result(text, *, native=True, preflight=False, identity_live=False, scanout=False, graphics=False, rc6=False,
           display_bars=False, close_io=False, fresh_range=False, upper_drain=False, private_frame=False, fenced_drain=False, surface=False, proxy=False, mailbox=False, split=False, isolate=False, retire=False, route=False, shadow=False, plan=False, bar=False, owner=False, watch=False, trace=False, signals=False, mask=False, order=False, color=False):
    if split:
        return split_result(text, native)
    if any(line.startswith(SPLIT_ROW) for line in text.splitlines()):
        raise ValueError('Unexpected CPU split evidence')
    order |= color
    mask |= order
    signals |= mask
    trace |= signals
    watch |= trace
    owner |= watch
    bar |= owner
    plan |= bar
    shadow |= plan
    route |= shadow
    private_frame |= shadow
    retire |= route
    isolate |= retire
    mailbox |= isolate
    proxy |= mailbox
    surface |= proxy
    fenced_drain |= surface
    upper_drain |= fenced_drain
    fresh_range |= upper_drain or private_frame
    rc6 |= upper_drain
    close_io |= upper_drain
    graphics |= rc6 or close_io
    display_bars |= close_io or fresh_range
    scanout |= graphics or display_bars
    identity_live |= scanout
    scan_pages = GGTT_PAGES if fresh_range else APERTURE_PAGES
    census_us = 2_000_000 if fresh_range else 80_000
    lifetime_us = census_us + 20_000 + (100_000 if upper_drain else 0)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(ROW + ' v=')]
    if len(rows) != 1:
        raise ValueError('Missing or duplicate peer DMA boot receipt')
    report = fields(rows[0], ROW, KEYS, HEX, versions=(VERSION,))
    complete, retained = bool(report['complete']), bool(report['retained'])
    stage = report['stage']
    expected_checks = report['stopped'].bit_count()
    if identity_live:
        allowed_stages, completed_stages = (1, 2, 3, 4, 5, 7, 8, 9, IDENTITY_COMPLETE), (IDENTITY_COMPLETE,)
    elif preflight:
        completed_stages = (11, IDENTITY_PREFLIGHT)
        allowed_stages = (1, 2, 3, 4, *completed_stages)
    else:
        allowed_stages, completed_stages = range(1, 11), (10,)
    if (stage not in allowed_stages or report['pci_state'] > 5 or report['remap_state'] > 5
            or report['remap_stage'] > 7 or report['pci_writes'] > 48 or report['remap_writes'] > (14 if retire else 13)
            or report['proof_checks'] > 26 or report['stopped'] & ~0x03fffffc
            or any(report[k] > 1 for k in ('complete', 'retained', 'acquired', 'released'))
            or report['released'] > report['acquired'] or (retained and report['released'])
            or report['ggtt_writes'] or report['end'] and report['end'] < report['begin']
            or report['pci_writes'] and stage < 6 or report['remap_writes'] and stage < 7
            or complete != (stage in completed_stages and not retained)):
        raise ValueError('Invalid pre-driver peer DMA lifetime')
    if preflight and (any(report[k] for k in ('pci_state', 'pci_writes', 'stopped', 'remap_state', 'remap_stage',
                                              'remap_writes', 'proof_checks', 'table', 'begin', 'end'))
                      or (complete and (not native or not report['released'] or report['alias_reason']
                                        or not 0 < report['root'] < 1 << 32 or report['root'] & 4095
                                        or not report['before'] or report['before'] != report['after']
                                        or report['xhci_cmd'] & 3 or report['xhci_status'] & 0x801 != 1
                                        or not report['xhci_legacy'] or report['xhci_legacy'] & (1 << 16)))):
        raise ValueError('Invalid read-only peer DMA preflight')
    efi_rows = [line for line in lines if line.startswith(EFI_PREPARATION_ROW)]
    if efi_rows:
        if not preflight or len(efi_rows) != 1:
            raise ValueError('Unexpected or duplicate EFI peer-root preparation receipt')
        efi = fields(efi_rows[0], EFI_PREPARATION_ROW, ('v', 'root', 'digest', 'matched', 'authority'),
                     ('root', 'digest'), versions=(1,))
        if (efi['matched'] > 1 or efi['authority'] or bool(efi['root']) != bool(efi['digest'])
                or efi['root'] & 4095 or efi['root'] > 0x10000000 - 17 * 4096
                or efi['matched'] and (not native or not efi['root'] or report['root'] == efi['root'])):
            raise ValueError('Invalid EFI peer-root preparation evidence')
        report['efi_preparation'] = efi
    transition_rows = [line for line in lines if line.startswith(EFI_TRANSITION_ROW)]
    if transition_rows:
        preparation = report.get('efi_preparation', {})
        if not preflight or not preparation.get('root') or len(transition_rows) != 1:
            raise ValueError('Unexpected or duplicate EFI peer-remapper transition')
        registers = ('efi_status', 'kernel_status', 'efi_irta', 'kernel_irta')
        transition = fields(transition_rows[0], EFI_TRANSITION_ROW, ('v', *registers), registers, versions=(1,))
        if (transition['efi_status'] not in (0x41000000, 0xc3000000) or transition['kernel_status'] != 0x41000000
                or (preparation['matched'] and transition['efi_irta'] != transition['kernel_irta'])):
            raise ValueError('Invalid EFI peer-remapper transition')
        report['efi_transition'] = transition
    graphics_rows = [line for line in lines if line.startswith(EFI_GRAPHICS_ROW)]
    if graphics_rows:
        if not preflight or len(graphics_rows) != 1:
            raise ValueError('Unexpected or duplicate EFI graphics transition')
        registers = tuple(f'{side}_{reg}' for side in ('efi', 'kernel') for reg in ('command', 'request', 'ack'))
        evidence = fields(graphics_rows[0], EFI_GRAPHICS_ROW,
                          ('v', 'samples', 'backing', *registers, 'efi_mmio', 'kernel_mmio', 'authority'),
                          ('backing', *registers), versions=(1,))
        matched = report.get('efi_preparation', {}).get('matched', 0)
        if (evidence['authority'] or evidence['samples'] > 3
                or evidence['backing'] != (0x8c001000 if matched else 0)
                or evidence['samples'] and (not native or not matched or 'efi_transition' not in report)):
            raise ValueError('Invalid EFI graphics transition evidence')
        for bit, side in ((1, 'efi'), (2, 'kernel')):
            command, request, ack, mmio = (evidence[f'{side}_{key}'] for key in ('command', 'request', 'ack', 'mmio'))
            if (command >= 0xffff or request >= 0xffffffff or ack >= 0xffffffff or mmio > 1
                    or mmio and not command & 2 or not mmio and (request or ack)
                    or not evidence['samples'] & bit and (command or mmio)):
                raise ValueError('Invalid EFI graphics register sample')
        report['efi_graphics'] = evidence
    lifetime_rows = [line for line in lines if line.startswith(EFI_LIFETIME_ROW)]
    if lifetime_rows:
        transition = report.get('efi_transition', {})
        if not preflight or not native or not report.get('efi_preparation', {}).get('matched') or len(lifetime_rows) != 1:
            raise ValueError('Unexpected or duplicate EFI table lifetime receipt')
        evidence = fields(lifetime_rows[0], EFI_LIFETIME_ROW,
                          ('v', 'low', 'high', 'writable', 'reserved', 'pages', 'digest',
                           'irta_begin', 'irta_end', 'irta_attrs', 'efi_type', 'limine_type'),
                          ('low', 'high', 'digest', 'irta_begin', 'irta_end', 'irta_attrs', 'limine_type'), versions=(1,))
        present = validate_peer_lifetime(evidence, transition.get('kernel_irta', 0))
        if evidence['reserved'] & ~present or evidence['limine_type'] not in (*range(9), (1 << 64) - 1):
            raise ValueError('Invalid EFI table reservation evidence')
        report['efi_lifetime'] = evidence
    clone_rows = [line for line in lines if line.startswith(EFI_CLONE_ROW)]
    if clone_rows:
        lifetime = report.get('efi_lifetime', {})
        if (len(clone_rows) != 1 or lifetime.get('reserved') != 3 or lifetime.get('writable') != 0
                or (lifetime['efi_type'], lifetime['limine_type']) not in ((0, 1), (10, 3))):
            raise ValueError('Unexpected or duplicate EFI unpublished clone')
        clone = fields(clone_rows[0], EFI_CLONE_ROW, ('v', 'root', 'digest', 'source_digest', 'pages', 'authority'),
                       ('root', 'digest', 'source_digest'), versions=(1,))
        if (clone['authority'] or not clone['digest'] or
                (clone['root'], clone['source_digest'], clone['pages']) !=
                (lifetime['low'], lifetime['digest'], lifetime['pages'])):
            raise ValueError('EFI unpublished clone differs from source snapshot')
        report['efi_clone'] = clone
    if complete and not preflight and not identity_live and (not native or not report['released']
                     or report['remap_writes'] != 13
                     or report['pci_state'] != 3 or report['remap_state'] != 3 or report['remap_stage'] != 5
                     or report['pci_writes'] != 2 * expected_checks or report['proof_checks'] != expected_checks + 2
                     or not 0 < report['begin'] < report['end'] <= report['begin'] + 100_000
                     or not report['before'] or report['before'] != report['after'] or report['alias_reason']
                     or report['xhci_cmd'] & 3 or report['xhci_status'] & 0x801 != 1
                     or report['xhci_legacy'] & (1 << 16)
                     or not all(0 < report[k] < 1 << 32 and not report[k] & 4095 for k in ('root', 'table'))
                     or report['root'] == report['table']):
        raise ValueError('Peer DMA boot lacks full restoration evidence')
    if identity_live and (any(report[k] for k in ('pci_state', 'pci_writes', 'stopped', 'proof_checks', 'table'))
            or (complete and (not native or not report['released'] or report['remap_writes'] != (14 if retire else 13)
                or report['remap_state'] != 3 or report['remap_stage'] != 5
                or not 0 < report['begin'] < report['end'] <= report['begin'] + lifetime_us
                or not report['before'] or report['before'] != report['after'] or report['alias_reason']
                or report['xhci_cmd'] & 3 or report['xhci_status'] & 0x801 != 1
                or not report['xhci_legacy'] or report['xhci_legacy'] & (1 << 16)
                or not 0 < report['root'] < 1 << 32 or report['root'] & 4095))):
        raise ValueError('Identity root switch lacks preservation or full restoration evidence')
    if not native and (stage != 1 or any(report[k] for k in KEYS if k not in ('v', 'stage'))):
        raise ValueError('Emulation must refuse before pre-driver ownership')
    xhci_rows = [line for line in lines if line.startswith(XHCI_ROW)]
    if len(xhci_rows) > 1 or ((preflight or identity_live) and len(xhci_rows) != 1):
        raise ValueError('Missing or duplicate xHCI admission receipt')
    if xhci_rows:
        xhci = fields(xhci_rows[0], XHCI_ROW, XHCI_KEYS, XHCI_HEX)
        step = xhci['step']
        if (step > 7 or (stage < 3 and any(xhci[k] for k in XHCI_KEYS if k != 'v'))
                or (stage == 3 and not 1 <= step <= 6) or (stage > 3 and step != 7)
                or any(xhci[k] >= 1 << 32 for k in XHCI_HEX)
                or xhci['pci_command'] > 0xffff or xhci['ext'] > 0x3fffc
                or any(xhci[k] > 255 for k in ('mtrr', 'pat', 'effective'))
                or (step >= 3 and (xhci['id'] != 0x9cb18086 or xhci['bar_lo'] & ~15 != 0xc1600000
                                   or xhci['bar_hi'] or not xhci['pci_command'] & 2))
                or (step >= 4 and (xhci['mtrr'] or xhci['effective'] or xhci['pat'] > 7))):
            raise ValueError('Invalid xHCI admission receipt')
        report['xhci'] = xhci
    inventory_rows = [line for line in lines if line.startswith(INVENTORY_ROW)]
    if len(inventory_rows) > 1 or (inventory_rows and not (preflight or identity_live)):
        raise ValueError('Unexpected peer inventory receipt')
    if inventory_rows:
        inventory = fields(inventory_rows[0], INVENTORY_ROW, ('v', 'stable', 'bus_masters'), ('bus_masters',))
        if (inventory['stable'] > 1 or inventory['bus_masters'] & ~0x03fffffc
                or (complete and not inventory['stable']) or (stage < 4 and inventory['stable'])
                or (not inventory['stable'] and inventory['bus_masters'])):
            raise ValueError('Invalid read-only peer inventory receipt')
        report['inventory'] = inventory
    table_rows = [line for line in lines if line.startswith(TABLE_ROW)]
    if len(table_rows) > 1:
        raise ValueError('Duplicate peer table receipt')
    if table_rows:
        table = fields(table_rows[0], TABLE_ROW, ('v', 'step', 'page', 'released'), ('page',))
        step, page, released = table['step'], table['page'], table['released']
        if (step > 5 or released > 1 or (step < 2 and page) or (step >= 3 and not page)
                or (stage < 4 and step) or (not preflight and page != report['table'])
                or (page and (page >= 1 << 32 or page & 4095 or page == report['root']))
                or (released and (not page or not report['released']))
                or ((stage == IDENTITY_PREFLIGHT or identity_live) and (step or page or released))
                or (complete and stage not in (IDENTITY_PREFLIGHT, IDENTITY_COMPLETE) and (step != 5 or not released))):
            raise ValueError('Invalid peer table lifetime')
        report['table_lifetime'] = table
    identity_rows = [line for line in lines if line.startswith(IDENTITY_ROW)]
    if (len(identity_rows) > 1 or (identity_rows and (not (preflight or identity_live) or stage == 11))
            or ((stage == IDENTITY_PREFLIGHT or identity_live)
                and (not identity_rows or not inventory_rows or not table_rows))):
        raise ValueError('Unexpected or incomplete peer identity root receipt')
    if identity_rows:
        identity = fields(identity_rows[0], IDENTITY_ROW,
                          ('v', 'step', 'arena', 'private', 'pages', 'digest', 'released'),
                          ('arena', 'private', 'digest'))
        step, arena, private, pages, digest, released = (
            identity[k] for k in ('step', 'arena', 'private', 'pages', 'digest', 'released'))
        private_bytes = (SCANOUT_PAGES if scanout else 1) * 4096
        if (step > 5 or pages > 16 or released > 1 or digest >= 1 << 64
                or (step < 2 and (arena or private)) or (step >= 3 and (not arena or not private))
                or (stage < 4 and step) or (private and not arena) or (pages > 0) != (step >= 4)
                or bool(digest) != (step == 5) or (released and (not arena or not report['released']))
                or (arena and (arena & 4095 or arena + IDENTITY_ARENA_BYTES > 1 << 32))
                or (private and (private & 4095 or private + private_bytes > 1 << 32
                                 or private <= report['root'] < private + private_bytes
                                 or (arena < private + private_bytes
                                     and private < arena + IDENTITY_ARENA_BYTES)))
                or (arena and arena <= report['root'] < arena + IDENTITY_ARENA_BYTES)
                or (complete and (step != 5 or not released))):
            raise ValueError('Invalid peer identity root lifetime')
        report['identity'] = identity
    pci_rows = [line for line in lines if line.startswith(PCI_ROW)]
    if len(pci_rows) > 1 or (pci_rows and (preflight or identity_live or not native or stage < 6 or complete)):
        raise ValueError('Unexpected peer PCI exclusion receipt')
    if pci_rows:
        pci = fields(pci_rows[0], PCI_ROW, ('v', 'requester', 'lpc_exclusion_missing'), ('requester',))
        if (pci['requester'] != 0xf8 or pci['lpc_exclusion_missing'] != 1
                or not report['acquired'] or report['stopped'] & (1 << 13)):
            raise ValueError('Invalid LPC exclusion receipt')
        if not report['pci_writes'] and (stage != 6 or report['pci_state'] != 4 or report['stopped']
                or (report['released'] and (not report['before'] or report['before'] != report['after']))):
            raise ValueError('Invalid LPC exclusion refusal')
        report['pci_exclusion'] = pci
    switch_rows = [line for line in lines if line.startswith(SWITCH_ROW)]
    if len(switch_rows) != int(identity_live):
        raise ValueError('Unexpected or missing identity root switch receipt')
    if identity_live:
        words = ('active_status', 'active_root', 'irta_before', 'irta_active', 'irta_after')
        switch = fields(switch_rows[0], SWITCH_ROW, ('v', 'step', 'inventory', *words), words)
        step, snapshots = switch['step'], switch['inventory']
        if (step > 5 or snapshots > 3 or any(switch[k] >= 1 << 64 for k in words)
                or bool(snapshots) != bool(report['inventory']['stable'])
                or (stage < 5 and any(switch[k] for k in switch if k != 'v'))
                or (step and (stage < 7 or not snapshots or report['identity']['step'] != 5))
                or (step < 2 and (switch['active_root'] or switch['active_status'] or switch['irta_active']))
                or (step < 4 and switch['irta_after'])
                or (switch['active_root'] and (switch['active_root'] != report['identity']['arena']
                                              or switch['active_status'] != 0xc1000000))
                or (complete and (step != 5 or snapshots != 3 or not switch['active_root']
                    or switch['irta_before'] != switch['irta_active'] or switch['irta_before'] != switch['irta_after']))):
            raise ValueError('Invalid identity root transition or changed interrupt-remapping table')
        report['switch'] = switch
    scanout_rows = [line for line in lines if line.startswith(SCANOUT_ROW)]
    if len(scanout_rows) != int(scanout):
        raise ValueError('Unexpected or missing peer scanout receipt')
    if scanout:
        keys = ('v', 'pages', 'complete', 'begin', 'end', 'entries', 'maps', 'retired',
                'hash', 'frame0', 'frame1', 'reserved')
        sweep = fields(scanout_rows[0], SCANOUT_ROW, keys, ('hash',))
        pages, begun, ended = sweep['pages'], sweep['begin'], sweep['end']
        entries, maps, retired = (sweep[k] for k in ('entries', 'maps', 'retired'))
        delta = (sweep['frame1'] - sweep['frame0']) & 0xffffffff
        if (pages != (SCANOUT_PAGES if report['identity']['private'] else 0)
                or sweep['reserved'] != bool(pages) or sweep['complete'] > 1
                or entries > scan_pages or retired > maps or maps > scan_pages // 512
                or entries > maps * 512 or sweep['hash'] >= 1 << 64
                or sweep['frame0'] >= 1 << 32 or sweep['frame1'] >= 1 << 32
                or (not begun and any(sweep[k] for k in keys if k not in ('v', 'pages', 'reserved')))
                or (begun and not (report['switch']['step'] >= 3 and report['begin'] <= begun <= ended))
                or (sweep['complete'] and not (pages and begun < ended <= report['begin'] + census_us
                    and entries == scan_pages and retired == maps == scan_pages // 512
                    and sweep['hash'] and 1 <= delta <= (240 if fresh_range else 6)))
                or (complete and (not sweep['complete'] or ended >= report['end']))):
            raise ValueError('Invalid scanout coverage under active peer translation')
        report['scanout'] = sweep
    fresh_rows = [line for line in lines if line.startswith(FRESH_RANGE_ROW)]
    if len(fresh_rows) != int(fresh_range):
        raise ValueError('Unexpected or missing fresh-range receipt')
    if fresh_rows:
        keys = ('v', 'first', 'matches', 'fallback', 'returned')
        suffix = ' authority=none'
        if not fresh_rows[0].endswith(suffix):
            raise ValueError('Unexpected fresh-range authority')
        fresh = fields(fresh_rows[0][:-len(suffix)], FRESH_RANGE_ROW, keys, ('fallback',))
        first, matches, fallback, returned = (fresh[k] for k in keys[1:])
        if (first not in (0, FRESH_FIRST) or matches > SCANOUT_PAGES or returned > 1
                or (not first and (matches or fallback or returned))
                or (first and (not pages or not 4096 < fallback < 1 << 32 or fallback & 4095 != 1))
                or (first and matches > max(0, entries - FRESH_FIRST))
                or (sweep['complete'] and matches != SCANOUT_PAGES)
                or (returned and (retained or not report['released']))
                or (complete and not returned)
                or (not native and first)):
            raise ValueError('Invalid read-only upper GGTT loan')
        report['fresh_range'] = fresh
    tiled_rows = [line for line in lines if line.startswith(TILED_RANGE_ROW)]
    if len(tiled_rows) > 1 or tiled_rows and not fresh_range:
        raise ValueError('Unexpected fenced scanout receipt')
    if tiled_rows:
        suffix = ' authority=none'
        if not tiled_rows[0].endswith(suffix):
            raise ValueError('Unexpected fenced scanout authority')
        keys = ('v', 'first', 'pages', 'physical', 'matches', 'aliases', 'verified')
        tiled = fields(tiled_rows[0].removesuffix(suffix), TILED_RANGE_ROW, keys, ('physical',))
        first, count, physical, matches, aliases, verified = (tiled[k] for k in keys[1:])
        inside = max(0, min(entries - TILED_FIRST, SCANOUT_PAGES))
        if (verified > 1 or (not first and any((count, physical, matches, aliases, verified)))
                or (first and (first != TILED_FIRST or count != SCANOUT_PAGES or not sweep['begin']
                    or not fresh['first'] or physical != (fresh['fallback'] & ~4095) + first * 4096
                    or physical + count * 4096 > 1 << 32
                    or matches > inside or aliases > entries - inside))
                or (verified and not sweep['complete']) or (not native and first)):
            raise ValueError('Invalid fenced scanout observation')
        report['tiled_range'] = dict(tiled, unique=bool(verified and matches == count and not aliases))
    frame_rows = [line for line in lines if line.startswith(FRAME_ROW)]
    if len(frame_rows) != int(private_frame):
        raise ValueError('Unexpected or missing private framebuffer receipt')
    if private_frame:
        suffix = ' authority=none'
        if not frame_rows[0].endswith(suffix):
            raise ValueError('Unexpected GPU authority for private framebuffer')
        keys = ('v', 'physical', 'begin', 'end', 'copied', 'flushed', 'verified', 'digest', 'complete')
        image = fields(frame_rows[0].removesuffix(suffix), FRAME_ROW, keys, ('physical', 'digest'))
        start, finish, copied, flushed, verified, digest, ready = (image[k] for k in keys[2:])
        if (image['physical'] != report['identity']['private'] or ready > 1
                or not verified <= flushed <= copied <= SCANOUT_PAGES
                or (flushed and copied != SCANOUT_PAGES) or (verified and flushed != SCANOUT_PAGES)
                or (digest and (digest != FRAME_DIGEST or verified != SCANOUT_PAGES))
                or (not start and any((finish, copied, flushed, verified, digest, ready)))
                or (start and (not native or not sweep['complete'] or (start < ended if owner else not begun <= start <= ended)))
                or (finish and (finish < start or (not owner and finish > ended)))
                or (ready and (digest != FRAME_DIGEST or finish <= start or (not owner and finish != ended)))
                or (complete and not ready)):
            raise ValueError('Invalid private X-tiled image or isolation interval')
        report['private_frame'] = image
    bar_rows = [line for line in lines if line.startswith(DISPLAY_BARS_ROW)]
    if len(bar_rows) != int(display_bars):
        raise ValueError('Unexpected or missing peer graphics BAR receipt')
    if display_bars:
        row = bar_rows[0]
        if not row.endswith(' authority=none'):
            raise ValueError('Unexpected peer graphics BAR authority')
        bars = fields(row.removesuffix(' authority=none'), DISPLAY_BARS_ROW,
                      ('v', 'inventories', 'mmio', 'aperture'), ('mmio', 'aperture'))
        inventories = report['switch']['inventory']
        mmio, aperture = (0xc0000000, 0xb0000000) if inventories else (0, 0)
        if (bars['inventories'], bars['mmio'], bars['aperture']) != (inventories, mmio, aperture):
            raise ValueError('Graphics BAR observations do not match the remapper lifetime')
        report['display_bars'] = bars
    graphics_rows = [line for line in lines if line.startswith(GRAPHICS_DRAIN_ROW)]
    scope_rows = [line for line in lines if line.startswith(GRAPHICS_SCOPE_ROW)]
    if len(graphics_rows) != int(graphics) or len(scope_rows) != int(graphics):
        raise ValueError('Unexpected or missing joined graphics remapper receipts')
    if graphics:
        scope = fields(scope_rows[0], GRAPHICS_SCOPE_ROW, ('v', 'admitted', 'verified', 'guard', 'returned'))
        drain = fields(graphics_rows[0], GRAPHICS_DRAIN_ROW, GRAPHICS_DRAIN_SCHEMA.split(), GRAPHICS_DRAIN_HEX)
        started = any(drain[k] for k in drain if k != 'v')
        if (scope['guard'] > 3 or scope['returned'] > 1
                or scope['admitted'] > 1536 or scope['verified'] > scope['admitted']
                or (not native and any(scope[k] for k in scope if k != 'v'))
                or (scope['admitted'] and not scope['guard'])
                or (scope['returned'] and not report['released'])
                or (scope['verified'] and not started)
                or (started and (not sweep['complete'] or scope['admitted'] != 1536))
                or (drain['begin'] and not sweep['end'] <= drain['begin'] <= drain['end'])
                or (report['end'] and drain['end'] >= report['end'])):
            raise ValueError('Invalid graphics drain outside the active peer lifetime')
        proof = (graphics_drain_result(drain, earliest=sweep['end'], retained=retained, close_io=close_io) if started else
                 dict(raw=drain, pci_hold_completed=False, remapper_drained=False))
        if complete and (not proof['pci_hold_completed'] or scope['verified'] != 1536
                         or scope['guard'] != 3 or not scope['returned']):
            raise ValueError('Incomplete graphics drain or scope return')
        report['graphics_drain'] = proof
        report['graphics_scope'] = scope
    joined = [line for line in lines if line.startswith(JOINED_ROW)]
    if len(joined) != int(display_bars and graphics):
        raise ValueError('Unexpected or missing joined restoration boundary')
    if joined:
        restore = fields(joined[0], JOINED_ROW, ('v', 'restore_begin'))
        at = restore['restore_begin']
        if ((report['switch']['step'] >= 4 and not at)
                or (at and not (stage >= 8 and report['switch']['step'] >= 3
                                and report['begin'] < at <= report['begin'] + lifetime_us
                                and max(sweep['end'], drain['end']) <= at))
                or (report['end'] and at >= report['end'])):
            raise ValueError('Graphics drain must close before peer root restoration')
        report['joined_restore'] = restore
    io_decode = [line for line in lines if line.startswith(IO_DECODE_ROW)]
    if len(io_decode) != int(close_io):
        raise ValueError('Unexpected or missing graphics I/O decode receipt')
    if close_io:
        observed = fields(io_decode[0], IO_DECODE_ROW, ('v', 'iobar', 'held_checks'), ('iobar',))
        iobar, checks = observed['iobar'], observed['held_checks']
        if ((iobar and not (1 < iobar < 1 << 16 and iobar & 63 == 1))
                or (checks and (not iobar or not drain['pci_writes'])) or checks >= 1 << 32
                or (proof['remapper_drained'] and checks < drain['guards'])
                or (complete and (not iobar or not checks))):
            raise ValueError('Incomplete graphics I/O decode hold')
        report['io_decode'] = observed
    pch_rows = [line for line in lines if line.startswith(PCH_SMI_ROW)]
    if len(pch_rows) > (2 if native and close_io else 0):
        raise ValueError('Unexpected PCH SMI samples')
    if pch_rows:
        trap_words = ('trap0', 'trap1', 'trap2', 'trap3')
        control_words = ('pmcon', 'enable', 'status', 'trap_status')
        words = (*control_words, *trap_words)
        samples = [fields(line, PCH_SMI_ROW, ('v', 'phase', 'begin', 'end', *words, 'authority'), words)
                   for line in pch_rows]
        for phase, sample in enumerate(samples):
            if (sample['phase'] != phase or not 0 < sample['begin'] < sample['end'] <= sample['begin'] + 10_000
                    or sample['authority'] or sample['pmcon'] >= 0xffff
                    or any(sample[key] >= 0xffffffff for key in control_words[1:])
                    or any(sample[key] == 0xffffffffffffffff for key in trap_words)):
                raise ValueError('Invalid PCH SMI sample')
            sample['armed_traps'] = sum((sample[key] & 1) << i for i, key in enumerate(trap_words))
        if (stage < 4 or (report['begin'] and samples[0]['end'] > report['begin'])
                or (len(samples) == 2 and ((stage != IDENTITY_COMPLETE and not (mailbox and stage == 9)) or report['switch']['step'] != 5
                                           or not report['end'] or samples[1]['begin'] < report['end']))):
            raise ValueError('PCH SMI sample escaped the remapper boundaries')
        report['pch_smi'] = samples
    rc6_rows = [line for line in lines if line.startswith(RC6_ROW)]
    if len(rc6_rows) > (3 if rc6 and native else 0):
        raise ValueError('Unexpected or duplicate RC6 sampling phase')
    if rc6:
        words = ('core0', 'core1', 'residency', 'request0', 'ack0', 'request1', 'ack1', 'pte')
        points = [fields(line, RC6_ROW, ('v', 'phase', 'begin', 'end', *words), words) for line in rc6_rows]
        intervals = ((drain['begin'], drain['vtd_begin'] or drain['end']),
                     (drain['vtd_end'], drain['end']), (drain['vtd_end'], drain['end']))
        for phase, point in enumerate(points):
            start, end = intervals[phase]
            if (point['phase'] != phase or not 0 < start <= point['begin'] < point['end'] <= end
                    or not 0x8b800001 <= point['pte'] < 0x90000000 or point['pte'] & 4095 != 1
                    or (upper_drain and point['pte'] != fresh['fallback'])
                    or any(point[k] >= 0xffffffff for k in words if k != 'pte')
                    or (phase and (points[phase - 1]['end'] > point['begin'] or point['pte'] != points[0]['pte']))):
                raise ValueError('RC6 sample escaped the admitted graphics hold')
        if complete and len(points) != 3:
            raise ValueError('Incomplete upper GGTT observation around the graphics drain')
        report['rc6_observation'] = dict(
            points=points, all_samples_rc6=len(points) == 3 and all(
                p['core0'] & 7 == p['core1'] & 7 == 3 and not ((p['request0'] | p['request1']) & 0xffff)
                and not (p['ack0'] | p['ack1']) for p in points),
            residency_ticks_delta=(points[-1]['residency'] - points[0]['residency']) & 0xffffffff if points else 0)
    fenced_rows = [line for line in lines if line.startswith(FENCED_ROW)]
    if len(fenced_rows) != int(fenced_drain):
        raise ValueError('Missing or unexpected fenced receipt')
    if fenced_drain:
        suffix = ' authority=none'
        if not fenced_rows[0].endswith(suffix) or not tiled_rows:
            raise ValueError('Invalid fenced observation')
        proof = fields(fenced_rows[0].removesuffix(suffix), FENCED_ROW,
                       ('v', 'root', 'passes', 'entries'), ('root',))
        if (identity['step'] == 5 and fenced_identity(identity['arena'], identity['private'], proxy=proxy, mailbox=mailbox)
                != (identity['pages'], identity['digest'])):
            raise ValueError('Peer tables differ from the RMRR exclusion policy')
        if (proof['root'] != switch['active_root'] or proof['passes'] != len(points)
                or proof['entries'] != SCANOUT_PAGES * len(points)
                or (points and (not proof['root'] or not report['tiled_range']['unique']
                                or tiled['physical'] != 0x8d081000))
                or (complete and not report['graphics_drain']['remapper_drained'])):
            raise ValueError('Unverified alternate translations across graphics drain')
        report['fenced'] = proof
    surface_rows = [line for line in lines if line.startswith(SURFACE_ROW)]
    if len(surface_rows) != int(surface):
        raise ValueError('Missing or unexpected alternate CPU guard receipt')
    if surface:
        suffix = ' authority=none'
        if not surface_rows[0].endswith(suffix):
            raise ValueError('Unexpected surface authority')
        keys = ('v', 'epoch', 'aperture', 'physical', 'pages', 'pins', 'routes', 'strap', 'blockers', 'fault')
        obs = fields(surface_rows[0].removesuffix(suffix), SURFACE_ROW, keys, ('aperture', 'physical', 'strap'))
        epoch, aperture, physical, pages, pins, routes, strap, blockers, fault = (obs[k] for k in keys[1:])
        expected = (0xb1080000, 0x8d081000, SCANOUT_PAGES) if epoch else (0, 0, 0)
        if (epoch >= 1 << 64 or bool(epoch) != bool(scope['guard'])
                or (aperture, physical, pages) != expected or pins > 4 or routes > 6
                or (pins and (not epoch or not sweep['complete'])) or (started and pins != 4)
                or (routes and (not started or not report['tiled_range']['unique'] or not drain['pci_writes']))
                or not 2 * len(points) <= routes <= 2 * len(points) + 2
                or strap >= 1 << 32 or blockers > 63 or fault >= 1 << 32
                or (not routes and (strap or blockers))
                or (routes and not blockers and (strap & 0xc4100000) != 0x100000)
                or (complete and (routes != 6 or blockers or fault or physical != tiled['physical']))
                or (not native and any(obs[k] for k in keys[1:]))):
            raise ValueError('Invalid alternate CPU guard or display reader observation')
        report['surface'] = obs
    proxy_rows = [line for line in lines if line.startswith(PROXY_ROW)]
    if len(proxy_rows) != int(proxy):
        raise ValueError('Missing or unexpected display audio receipt')
    if proxy:
        if not proxy_rows[0].endswith(suffix):
            raise ValueError('Unexpected proxy authority')
        keys = ('v', 'samples', 'checks', 'command', 'strap', 'video', 'codec', 'audio', 'well', 'smi')
        data = fields(proxy_rows[0].removesuffix(suffix), PROXY_ROW, keys, keys[3:9])
        count, checks, cmd, fuse, video, codec, audio, well, smi = (data[k] for k in keys[1:])
        if (count > 2 or checks >= 1 << 32 or checks < 2 * count or cmd >= 65536
                or (cmd & 7) != (6 if checks else 0) or smi >= 1 << 64
                or max(fuse, video, codec, audio, well) >= 1 << 32
                or (not count and (epoch or fuse or video or codec or audio or well or smi))
                or (count and ((fuse & 0xc4100000) != 0x100000 or video >> 31 or codec != 0x80862808
                               or audio & (1 << 30) or well == 0xffffffff or not well & (1 << 30)))
                or (complete and (count != 2 or checks < 7 or strap != fuse))
                or (count == 2 and not complete and not (mailbox and stage == 9))
                or (not native and any(data[k] for k in keys[1:]))):
            raise ValueError('Invalid display audio exclusion or wireless observation')
        report['proxy'] = data
    mailbox_rows = [line for line in lines if line.startswith(MAILBOX_ROW)]
    if len(mailbox_rows) != int(mailbox):
        raise ValueError('Missing or unexpected firmware mailbox receipt')
    if mailbox:
        if not mailbox_rows[0].endswith(suffix):
            raise ValueError('Unexpected firmware authority')
        keys = ('v', 'nvs', 'pages', 'checks', 'asls', 'swsci', 'stable')
        box = fields(mailbox_rows[0].removesuffix(suffix), MAILBOX_ROW, keys, ('asls', 'swsci'), versions=(1, 2))
        nvs, pages, checks, asls, swsci, stable = (box[k] for k in keys[1:])
        if (nvs > 1 or pages != (3 if epoch else 0) or checks >= 1 << 32
                or (checks and (not nvs or not pch_rows)) or (pages and not checks)
                or max(asls, swsci) >= 1 << 32 or (not pages and (asls or swsci))
                or (report['switch']['step'] and (not pages or (asls, swsci) != (0x8ad03190, 0x8000)))
                or stable != int(complete)
                or (complete and (checks < 7 or checks + 1 != data['checks'] or len(pch_rows) != 2
                                  or any(report['pch_smi'][0][k] != report['pch_smi'][1][k]
                                         for k in (*control_words, *trap_words))))
                or (not native and any(box[k] for k in keys[1:]))):
            raise ValueError('Invalid firmware mailbox guard or changed routing')
        report['mailbox'] = box
    isolation = [line for line in lines if line.startswith(ISOLATE_ROW)]
    if len(isolation) != int(isolate):
        raise ValueError('Missing or unexpected joint DMA and CPU isolation receipt')
    if isolate:
        if not isolation[0].endswith(suffix) or box['v'] != 2:
            raise ValueError('Invalid isolation authority or mailbox version')
        keys = 'v passed step table original restored invlpg neighbors absent returned guard epoch'.split()
        r = fields(isolation[0].removesuffix(suffix), ISOLATE_ROW, keys, ('table','original','restored'))
        step = r['step']
        if (retained or r['passed'] > 1 or step not in (0, 1, 2, 7)
                or (not native and any(r[k] for k in keys[1:]))
                or (not step and (r['table'] or r['original']))
                or (step and (identity['step'] != 5 or identity['pages'] >= 16 or not identity['released']
                              or not nvs or not count or r['table'] != identity['arena'] + 15*4096))
                or r['guard'] != scope['guard'] or r['epoch'] != epoch or r['guard'] not in (0, 3)
                or (step != 7 and any(r[k] for k in ('passed','guard','restored','invlpg','neighbors','absent','returned')))
                or (step == 7 and (r['original'] != 0x8ac000a3 or r['restored'] not in (0x8ac000a3, 0x8ac000e3)
                                   or r['invlpg'] != 1030 or r['neighbors'] != 509 or r['absent'] != 2 or r['returned'] != 512))
                or (switch['step'] and (step != 7 or not epoch or not scope['returned']))
                or (r['passed'] and (switch['step'] != 5 or scope['verified'] != 1536
                                     or not report['graphics_drain']['remapper_drained']))
                or (complete and not r['passed'])):
            raise ValueError('Invalid CPU split around peer DMA lifetime')
        report['isolation'] = r
    memory = [line for line in lines if line.startswith(MEMORY_ROW)]
    if len(memory) != int(retire):
        raise ValueError('Missing or unexpected system memory drain receipt')
    if retire:
        if not memory[0].endswith(suffix):
            raise ValueError('Unexpected memory drain authority')
        keys = 'v complete begin end ack checks pins passes matches destination engines l3'.split()
        mem = fields(memory[0].removesuffix(suffix), MEMORY_ROW, keys, ('ack',))
        done, begin, end, ack, checks, upper, passes, matches = (mem[k] for k in keys[1:9])
        # Two 11-read root policies, two three-read IRTA checks, two fault
        # reads, three command accesses, final readback and closing guard.
        # Each of 1..256 polls adds GSTS and IOTLB reads.
        valid_checks = 37 <= checks <= 547 and checks % 2 == 1
        if (any(mem[k] for k in keys[9:]) or done > 1 or upper > 3 or passes > 3
                or matches != passes * SCANOUT_PAGES or not len(points) <= passes <= len(points)+1
                or (not native and any(mem[k] for k in keys[1:]))
                or (upper and (not epoch or not sweep['complete']))
                or (passes and (upper != 3 or not drain['pci_writes']))
                or (not begin and (end or ack or checks or done))
                or (begin and (not points or not points[0]['end'] <= begin < drain['end']))
                or (done and (not begin < end <= drain['end'] or ack != 0x12030000
                              or not valid_checks or report['remap_writes'] != 14))
                or (drain['vtd_begin'] and (not done or end > drain['vtd_begin']))
                or (complete and (not done or passes != 3 or not drain['complete']
                                  or not points[0]['end'] <= begin < end <= drain['vtd_begin']
                                  < drain['vtd_end'] <= points[1]['begin']))):
            raise ValueError('Invalid memory drain ordering, scope or upper GGTT observation')
        report['system_memory'] = mem
    routes = [line for line in lines if line.startswith(ROUTE_ROW)]
    if len(routes) != int(route):
        raise ValueError('Missing or unexpected destination route receipt')
    if route:
        if not routes[0].endswith(suffix):
            raise ValueError('Unexpected destination route authority')
        keys = 'v complete samples first second begin end maps retired pinned hash phase mismatch actual posted'.split()
        layout = fields(routes[0].removesuffix(suffix), ROUTE_ROW, keys, ('hash', 'actual'))
        done, samples, first, second, begin, end, maps, retired, pinned, digest, phase, bad, actual, posted = (
            layout[k] for k in keys[1:])
        expected = 0x8c001001 + ((bad-1)*4096 if 0 < bad <= 16383 else 0)
        if (posted or done > 1 or samples > 6 or phase > 1 or bad > scan_pages
                or max(digest,actual) >= 1 << 64 or max(first,second) > scan_pages
                or first > sweep['entries'] or (first and not samples)
                or (not bad and (phase or actual))
                or (bad and (bad != (second if phase else first)+1 or actual == expected))
                or (sweep['complete'] and (first != scan_pages or sweep['hash'] != 0xc9a9606e1812d325))
                or (not begin and (second or end or maps or retired or pinned or digest or phase or done))
                or (begin and (not mem['complete'] or not drain['complete'] or samples < 5
                               or not drain['end'] <= begin <= end <= restore['restore_begin']
                               or first != scan_pages or maps != retired or maps > 2041 or pinned > 7
                               or second > 512*(maps+pinned)))
                or (done and (bad or samples != 6 or second != scan_pages or maps != 2041 or pinned != 7
                              or digest != sweep['hash'] or not begin < end < report['begin'] + census_us))
                or (complete and not done) or (not native and any(layout[k] for k in keys[1:]))):
            raise ValueError('Invalid GGTT destination layout or lifetime')
        report['destination_layout'] = layout
    shadows = [line for line in lines if line.startswith(SHADOW_ROW)]
    if len(shadows) != int(shadow):
        raise ValueError('Missing or unexpected private image recheck')
    if shadow:
        if not shadows[0].endswith(suffix):
            raise ValueError('Unexpected shadow authority')
        keys = 'v trees begin end verified digest'.split()
        check = fields(shadows[0].removesuffix(suffix), SHADOW_ROW, keys, ('digest',))
        trees, start, finish, verified, digest = (check[k] for k in keys[1:])
        if (trees > 4 or verified > SCANOUT_PAGES or (trees and not sweep['complete'])
                or (image['begin'] and not trees) or (trees >= (3 if owner else 2) and not image['complete'])
                or (drain['begin'] and trees < 2) or (trees >= 3 and not layout['complete'])
                or (not start and (verified or digest or finish))
                or (start and (trees < 3 or not layout['end'] <= start < report['begin'] + census_us))
                or (digest and (digest != FRAME_DIGEST or verified != SCANOUT_PAGES))
                or (trees == 4 and (not digest or not start < finish <= restore['restore_begin']
                                    or finish >= report['begin'] + census_us))
                or (finish and trees != 4) or (complete and trees != 4)
                or (not native and any(check[k] for k in keys[1:]))):
            raise ValueError('Invalid private image recheck or DMA tree lifetime')
        report['shadow'] = check
    plans = [line for line in lines if line.startswith(PLAN_ROW)]
    if len(plans) != int(plan):
        raise ValueError('Missing or unexpected upper mapping plan')
    if plan:
        if not plans[0].endswith(suffix):
            raise ValueError('Unexpected upper mapping authority')
        keys = 'v samples fault base mask remap limit image planned restored hash stores'.split()
        trial = fields(plans[0].removesuffix(suffix), PLAN_ROW, keys, (*keys[3:8], 'hash'))
        samples, fault, address, count, restored, digest = (trial[k] for k in
            ('samples', 'fault', 'image', 'planned', 'restored', 'hash'))
        bounds = tuple(trial[k] for k in keys[3:7])
        expected = 14695981039346656037
        for i in range(SCANOUT_PAGES):
            expected = ((expected ^ (address + i*4096 + 1)) * 1099511628211) & ((1 << 64) - 1)
        if (trial['stores'] or samples > 6 or (fault and (fault != samples+1 or fault > 6))
                or (not fault and bounds != ((0x1ff000000, 0x7fff000c00, 0x1ff000001, 0x26ef00001)
                                              if samples else (0, 0, 0, 0)))
                or ((samples or fault) and not sweep['complete']) or (trees and not samples)
                or (samples >= 2 and trees < 2) or (samples >= 5 and not owner and not layout['complete'])
                or (address and (samples < 5 or address != image['physical']
                                 or address + SCANOUT_PAGES*4096 > 0x8b800000))
                or (not address and (count or restored or digest))
                or not restored <= count <= SCANOUT_PAGES or (restored and count != SCANOUT_PAGES)
                or (digest and (digest != expected or restored != SCANOUT_PAGES))
                or (trees >= 3 and not digest) or (samples == 6 and trees != 4)
                or (complete and (samples != 6 or fault or digest != expected))
                or (not native and any(trial[k] for k in keys[1:]))):
            raise ValueError('Invalid Air memory decode or upper mapping rehearsal')
        report['mapping_plan'] = trial
    windows = [line for line in lines if line.startswith(BAR_ROW)]
    if len(windows) != int(bar):
        raise ValueError('Missing or unexpected BAR0 guard receipt')
    if bar:
        if not windows[0].endswith(suffix):
            raise ValueError('Unexpected BAR0 authority')
        keys = 'v passes reads fault page frame0 frame1 peer engines l3'.split()
        window = fields(windows[0].removesuffix(suffix), BAR_ROW, keys, ('page',))
        audits, ordered, failure, page, first_frame, last_frame = (window[k] for k in keys[1:7])
        if (any(window[k] for k in keys[7:]) or audits > 2 or ordered > 3 or failure > 5
                or max(first_frame,last_frame) >= 0xffffffff
                or (page and failure not in (2,3,4))
                or (failure == 2 and not 0x8b800 <= page < 0x8c000)
                or (failure in (3,4) and page and not 0xc0000 <= page < 0xc1000)
                or (not audits and (ordered or first_frame or sweep['entries']))
                or (audits and (not epoch or not sweep['begin']))
                or (audits < 2 and last_frame)
                or (sweep['complete'] and ((sweep['frame0']-first_frame) & 0xffffffff) > 2)
                or not mem['passes'] <= ordered <= mem['passes']+1
                or (ordered and (not sweep['complete'] or not drain['pci_writes']))
                or (audits == 2 and (failure or ordered != 3 or trial['samples'] != 6
                                     or ((last_frame-drain['frame1']) & 0xffffffff) > 240))
                or (complete and audits != 2) or (not native and any(window[k] for k in keys[1:]))):
            raise ValueError('Invalid CPU register exclusion or read ordering')
        report['cpu_bar'] = window
    owners = [line for line in lines if line.startswith(OWNER_ROW)]
    if len(owners) != int(owner):
        raise ValueError('Missing or unexpected boot frame owner')
    if owner:
        if not owners[0].endswith(suffix):
            raise ValueError('Unexpected boot frame authority')
        keys = ('v phase failed checks begin planned end limit display guard cpu dma upper lower '
                'image peer_end graphics_end hardware').split()
        lease = fields(owners[0].removesuffix(suffix), OWNER_ROW, keys, ('cpu','dma','image'))
        phase, failed, checks, begin, planned, end, limit = (lease[k] for k in keys[1:8])
        if (lease['hardware'] or phase not in (0,5,6) or checks >= 1 << 32
                or (not phase and (any(lease[k] for k in keys[1:]) or image['begin'] or trial['image']))
                or (phase and (not native or len(points) != 3 or not mem['complete']
                               or not points[2]['end'] <= begin <= drain['end']))
                or (phase == 6 and (not 1 <= failed <= 4 or end))
                or (phase == 5 and (failed or checks < 8 or not image['complete'] or not trial['hash']
                                    or not begin <= image['begin'] < image['end'] <= planned <= end
                                    or not end < limit or end > drain['end']))
                or (phase and (phase == 5 or checks) and (
                    not lease['display'] or lease['guard'] != epoch or not lease['upper']
                    or not lease['lower'] or lease['upper'] == lease['lower']
                    or not 0 < lease['cpu'] < 1 << 39 or lease['cpu'] % 4096
                    or lease['dma'] != switch['active_root'] or lease['image'] != identity['private']
                    or lease['peer_end'] != mem['end'] or lease['graphics_end'] != drain['vtd_end']
                    or limit != min(drain['begin']+95000, report['begin']+census_us)))
                or (image['begin'] and not begin <= image['begin'] < min(limit,drain['end']))
                or (image['end'] and (image['end'] >= limit or image['end'] > drain['end']))
                or (planned and not image['end'] <= planned < limit)
                or (complete and phase != 5)):
            raise ValueError('Invalid boot frame ownership or PCI hold lifetime')
        report['boot_owner'] = lease
    monitors = [line for line in lines if line.startswith(WATCH_ROW)]
    if len(monitors) != int(watch):
        raise ValueError('Missing or unexpected DMA monitor')
    if watch:
        if not monitors[0].endswith(suffix):
            raise ValueError('Unexpected DMA monitor authority')
        keys = 'v checks rounds context phases pairs fault begin end destination engines l3'.split()
        monitor = fields(monitors[0].removesuffix(suffix), WATCH_ROW, keys, ('context',))
        samples, rounds, context, phases, pairs, failure, opened, closed = (monitor[k] for k in keys[1:9])
        if (any(monitor[k] for k in keys[9:]) or failure > 19 or pairs > SCANOUT_PAGES
                or context not in (0,0x08000000,0x28000000) or phases not in (0,1,3,7,15)
                or (not phase and any(monitor[k] for k in keys[1:]))
                or (samples and (not phases or not context or not rounds or not opened))
                or rounds > samples+1 or samples > checks+2
                or (pairs and phases != 15) or (closed and pairs != SCANOUT_PAGES)
                or (opened and not begin <= opened <= drain['end'])
                or (closed and not planned < closed <= drain['end'])
                or (phase == 5 and (failure or samples != checks+1 or phases != 15
                                    or not opened <= image['begin'] or not closed or closed > end
                                    or rounds < (samples+63)//64 + 2
                                    or (not signals and any(points[2][k] != 0x40800000 for k in ('core0','core1')))
                                    or (not mask and any(points[2][f'request{i}'] != 0x10000
                                                         or points[2][f'ack{i}'] for i in range(2)))))):
            raise ValueError('Invalid DMA monitor or closing destination checks')
        report['monitor'] = monitor
    traces = [line for line in lines if line.startswith(TRACE_ROW)]
    if len(traces) != int(trace):
        raise ValueError('Missing or unexpected first failure trace')
    if trace:
        report['trace'] = first_failure(traces[0], monitor, lease, points, report['proxy'], drain, mask=mask)
    activity = [line for line in lines if line.startswith(SIGNALS_ROW)]
    if len(activity) != int(signals):
        raise ValueError('Missing or unexpected GT signals')
    if signals:
        if not activity[0].endswith(suffix):
            raise ValueError('Unexpected GT signal authority')
        keys = 'v neither wake active both engines destination'.split()
        counts = fields(activity[0].removesuffix(suffix), SIGNALS_ROW, keys)
        failure_row = report['trace']
        # A failed residency or SMI check follows an accepted core read.
        accepted = samples + int(failure_row['step'] > 3)
        if (sum(counts[k] for k in keys[1:5]) != accepted or counts['engines'] or counts['destination']
                or ((samples or rounds) and (len(points) != 3 or any(
                    points[2][k] & 0x3fffffff != 0x00800000 for k in ('core0','core1'))))
                or (failure_row['step'] == 3 and failure_row['valid']
                    and failure_row['observed'] & 0x3fffffff == 0x00800000)):
            raise ValueError('Inconsistent GT core status or signal counts')
        report['signals'] = counts
    masks = [line for line in lines if line.startswith(MASK_ROW)]
    if len(masks) != int(mask):
        raise ValueError('Missing or unexpected forcewake mask')
    if mask:
        if not masks[0].endswith(suffix):
            raise ValueError('Unexpected forcewake authority')
        words = fields(masks[0].removesuffix(suffix), MASK_ROW, ('v','zero','nonzero','seen'), ('seen',))
        # Requests are checked before ACK, core, residency and SMI.
        accepted = samples + int(failure_row['step'] > 1)
        if (words['zero'] + words['nonzero'] != accepted or words['seen'] > 0xffff
                or bool(words['nonzero']) != bool(words['seen'])
                or ((samples or rounds) and (len(points) != 3 or any(
                    points[2][f'request{i}'] & 0xffff or points[2][f'ack{i}'] for i in range(2))))):
            raise ValueError('Inconsistent forcewake requests, masks or acknowledgements')
        report['forcewake_masks'] = words
    orders = [line for line in lines if line.startswith(ORDER_ROW)]
    if len(orders) != int(order) or (orders and not orders[0].endswith(suffix)):
        raise ValueError('Missing or unexpected PCIe ordering receipt')
    if order:
        express = 0x03ff1f00
        flags = ('relaxed', 'no_snoop', 'ido', 'pending')
        keys = ('v', 'rounds', 'fault', 'before', 'after', *flags, 'destination', 'engines')
        obs = fields(orders[0].removesuffix(suffix), ORDER_ROW, keys, flags)
        n, err, first, last = (obs[k] for k in keys[1:5])
        if (obs['destination'] or obs['engines'] or n > 2
                or any(obs[k] & ~express for k in flags)
                or (not n and (first or any(obs[k] for k in flags)))
                or (not native and (n or err))
                or (err and not (1 <= err <= 27 or 40 <= err <= 44 or 48 <= err <= 57))
                or bool(n or err) != bool(points)
                or (n and not points[0]['end'] <= first <= (mem['begin'] or drain['end']))
                or (mem['begin'] and not n)
                or (n < 2 and last)
                or (n == 2 and (err or lease['phase'] != 5 or last >= lease['limit'] or not lease['end'] <= last <= drain['end']))
                or (n == 1 and bool(err) != (lease['phase'] == 5))
                or (complete and n != 2)):
            raise ValueError('Invalid PCIe ordering samples or hold lifetime')
        masters = report['inventory']['bus_masters']
        report['ordering'] = dict(obs, integrated_masters=masters & ~express,
                                  express_masters=masters & express)
    alias_rows = [line for line in lines if line.startswith(ALIAS_ROW)]
    expected = mailbox and box['v'] == 2 and fault == 12 and not epoch and stage == 5
    if bool(alias_rows) != expected:
        raise ValueError('Missing or unexpected CPU mapping diagnosis')
    if expected:
        if (not native or complete or retained or not report['released'] or report['switch']['step']
                or report['pci_writes'] or report['remap_writes'] or drain['pci_writes']
                or not nvs or checks != 1 or data['samples'] != 1 or data['checks'] != 2):
            raise ValueError('CPU conflict outside the pre-switch refusal path')
        report['alias_diagnosis'] = alias_diagnosis(alias_rows, lines)
    calibration = color_result(lines, color and complete)
    if calibration is not None:
        if any(w['backing'] != report['after'] for w in calibration['samples']):
            raise ValueError('Calibration backing differs from the restored boot framebuffer')
        report['color'] = calibration
        complete = bool(calibration['complete'])
        retained |= bool(calibration['retained'])
    marker = 'laptop-capture: completed=' + ('yes' if complete else 'NO')
    if [line for line in lines if line.startswith('laptop-capture: completed=')] != [marker]:
        raise ValueError('Peer control and capture completion differ')
    return dict(version=VERSION, complete=complete, diagnostic_complete=complete, native_complete=False,
                retained=retained, peer_boot=report)


def checkpoint(pre, terminal, native=False, *, preflight=False, identity_live=False, scanout=False, graphics=False,
               rc6=False, display_bars=False, close_io=False, fresh_range=False, upper_drain=False, private_frame=False, fenced_drain=False, surface=False, proxy=False, mailbox=False, split=False, isolate=False, retire=False, route=False, shadow=False, plan=False, bar=False, owner=False, watch=False, trace=False, signals=False, mask=False, order=False, color=False):
    checkpoint_prefixes = ('laptop-capture: boot options=', 'intel-display-', 'intel-backing-',
                           'intel-cache-', ROW + ' v=', XHCI_ROW, INVENTORY_ROW, TABLE_ROW, PCI_ROW, IDENTITY_ROW,
                           EFI_PREPARATION_ROW, EFI_TRANSITION_ROW, EFI_GRAPHICS_ROW, EFI_LIFETIME_ROW, EFI_CLONE_ROW,
                           SWITCH_ROW, SCANOUT_ROW, DISPLAY_BARS_ROW, GRAPHICS_DRAIN_ROW, GRAPHICS_SCOPE_ROW,
                           JOINED_ROW, IO_DECODE_ROW, PCH_SMI_ROW, RC6_ROW, FRESH_RANGE_ROW, TILED_RANGE_ROW, FRAME_ROW, FENCED_ROW, SURFACE_ROW, PROXY_ROW, MAILBOX_ROW, ALIAS_ROW, SPLIT_ROW, ISOLATE_ROW, MEMORY_ROW, ROUTE_ROW, SHADOW_ROW, PLAN_ROW, BAR_ROW, OWNER_ROW, WATCH_ROW, TRACE_ROW, SIGNALS_ROW, MASK_ROW, ORDER_ROW)
    if mailbox or isolate or retire or route or shadow or plan or bar or owner or watch or trace or signals or mask or order or color:
        checkpoint_prefixes += ('hhdm offset:',)
    if color and any(line.startswith((COLOR_ROW, COLOR_WINDOW)) for line in pre.splitlines()):
        raise ValueError('Color measurement preceded the saved checkpoint')
    before = [line for line in pre.splitlines() if line.startswith(checkpoint_prefixes)]
    after = [line for line in terminal.splitlines() if line.startswith(checkpoint_prefixes)]
    commands = [line.split('=', 1)[1] for line in before if line.startswith(checkpoint_prefixes[0])]
    if before != after or len(commands) != 1 or not any(line.startswith((SPLIT_ROW if split else ROW) + ' v=') for line in before):
        raise ValueError('Pre-driver peer DMA checkpoint changed')
    mode = dict(preflight=preflight, identity_live=identity_live, scanout=scanout, graphics=graphics, rc6=rc6,
                display_bars=display_bars, close_io=close_io, fresh_range=fresh_range, upper_drain=upper_drain, private_frame=private_frame,
                fenced_drain=fenced_drain, surface=surface, proxy=proxy, mailbox=mailbox, split=split, isolate=isolate, retire=retire, route=route, shadow=shadow, plan=plan, bar=bar, owner=owner, watch=watch, trace=trace, signals=signals, mask=mask, order=order, color=color)
    recipe(commands[0], **mode)
    result(terminal, native=native, **mode)
    return True
