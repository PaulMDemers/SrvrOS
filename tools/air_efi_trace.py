"""Diagnostic receipts outside the immutable release on the unit's ESP."""
import re
import secrets
import struct
import zlib
from functools import reduce
from operator import or_

GRUB = 'AIRBOOT.ENV'
PROBE = 'AIRBOOT.LOG'
HEADER = b'SRVR-AIR-EFI-V1 '
STAGES = ('entered', 'capture', 'locate', 'allocate', 'install')
PEER_REGISTERS = ('status', 'version', 'cap', 'ecap', 'faults', 'pmen',
                  'root', 'irta', 'closing_status')
PEER_WRITER_LIMIT = 128
PEER_WRITERS = struct.Struct(f'<4sIQ{PEER_WRITER_LIMIT}I')
PEER_ROUTES = struct.Struct('<4s3I2Q4I2Q8I32Q')
PEER_ROUTE_OFFSET = 512 + 2 * PEER_WRITERS.size
PEER_LIFETIME = struct.Struct('<8s6Q3I4x')
PEER_LIFETIME_OFFSET = PEER_ROUTE_OFFSET + 2 * PEER_ROUTES.size
PEER_CLONE = struct.Struct('<8s3Q2I')
PEER_CLONE_OFFSET = PEER_LIFETIME_OFFSET + 2 * PEER_LIFETIME.size
AIR_DMAR_HASH = 0x722775ad66626863


def seed(release):
    if not re.fullmatch('[0-9a-f]{16}', release):
        raise ValueError('Invalid EFI trace release')
    nonce = secrets.token_hex(8)
    header = HEADER + f'{release} {nonce}\n'.encode()
    env = f'# GRUB Environment Block\nair_release={release}\nair_nonce={nonce}\nair_state=prepared\n'
    return {GRUB: env.encode().ljust(1024, b'#'), PROBE: header.ljust(512, b'\0')}


def decode(env, probe, release, nonce=None, *, peer=False):
    if peer:
        if len(probe) not in (512, PEER_ROUTE_OFFSET, PEER_LIFETIME_OFFSET, PEER_CLONE_OFFSET,
                              PEER_CLONE_OFFSET + PEER_CLONE.size):
            raise ValueError('Invalid EFI peer writer trace size')
        result = _decode_progress(env, probe[:512], release, nonce, peer=True)
        audits = result.get('peer_audit', {})
        if len(probe) > 512 and all(sample.get('version') != 3 for sample in audits.values()):
            raise ValueError('Unexpected EFI peer writer trace')
        for index, name in enumerate(('initial', 'closing')):
            offset = 512 + index * PEER_WRITERS.size
            block = probe[offset:offset + PEER_WRITERS.size]
            sample = audits.get(name, {})
            if sample.get('version') == 3:
                sample['writers'] = _decode_peer_writers(block, sample)
            elif any(block):
                raise ValueError('Unexpected EFI peer writer receipt')
        if len(probe) > PEER_ROUTE_OFFSET:
            routes = {}
            for index, name in enumerate(('initial', 'closing')):
                offset = PEER_ROUTE_OFFSET + index * PEER_ROUTES.size
                block = probe[offset:offset + PEER_ROUTES.size]
                if any(block):
                    routes[name] = _decode_peer_routes(block, audits.get(name, {}))
            if not routes:
                raise ValueError('Missing EFI requester routing receipt')
            result['peer_routes'] = routes
        if len(probe) > PEER_LIFETIME_OFFSET:
            lifetime = {}
            for index, name in enumerate(('initial', 'closing')):
                offset = PEER_LIFETIME_OFFSET + index * PEER_LIFETIME.size
                block = probe[offset:offset + PEER_LIFETIME.size]
                if any(block):
                    regs = result.get('peer_registers', {}).get(name, {})
                    lifetime[name] = _decode_peer_lifetime(block, audits.get(name, {}), regs.get('irta', 0))
            if not lifetime:
                raise ValueError('Missing EFI table lifetime receipt')
            result['peer_lifetime'] = lifetime
        if len(probe) > PEER_CLONE_OFFSET:
            magic, root, digest, source_digest, pages, padding = PEER_CLONE.unpack_from(probe, PEER_CLONE_OFFSET)
            initial = lifetime.get('initial', {})
            route = routes.get('initial', {})
            if (magic != b'AIRCLN01' or padding or not digest or not root
                    or initial != lifetime.get('closing') or initial.get('writable') != 0
                    or initial.get('efi_type') != 0 or not initial.get('high')
                    or route != routes.get('closing') or route.get('state') != 'disabled'
                    or route.get('graphics_root') != 0 or route.get('peer_context') is None
                    or None in route['pci_ids']
                    or (root, source_digest, pages) != (initial['low'], initial['digest'], initial['pages'])):
                raise ValueError('Invalid EFI unpublished clone receipt')
            result['peer_clone'] = dict(root=root, digest=digest, source_digest=source_digest, pages=pages)
        return result
    result = _decode_progress(env, probe[:512], release, nonce)
    if len(probe) > 512:
        clients = result.get('eg2_clients', {})
        if clients.get('state') != 'observed' or result.get('probe', {}).get('capture') != (2 << 32 | 6):
            raise ValueError('Missing completed capture for EFI GOP routes')
        result['gop_routes'] = _decode_routes(probe[512:], clients['children'])
    return result


def _instances(data):
    instances, nodes, pos = [], [], 0
    while pos + 4 <= len(data):
        kind, subtype, size = struct.unpack_from('<BBH', data, pos)
        if size < 4 or pos + size > len(data):
            break
        node = data[pos:pos + size]
        pos += size
        if kind != 0x7f:
            nodes.append(node.hex())
            continue
        if size != 4 or subtype not in (1, 255):
            break
        instances.append(nodes)
        nodes = []
        if subtype == 255:
            if pos == len(data):
                return instances
            break
    raise ValueError('Malformed EFI device path')


def _compare(active, other):
    comparisons = []
    for i, left in enumerate(active['instances']):
        for j, right in enumerate(other['instances']):
            common = 0
            for a, b in zip(left, right):
                if a != b:
                    break
                common += 1
            if left == right:
                relation = 'exact'
            elif common == len(right):
                relation = 'other-is-ancestor'
            elif common == len(left):
                relation = 'gop-is-ancestor'
            else:
                relation = 'diverged'
            comparisons.append(dict(gop_instance=i, other_instance=j, common_nodes=common, relation=relation))
    return comparisons


def _decode_routes(data, children):
    if (len(data) < 10 or data[:4] != b'GOP1'
            or struct.unpack_from('<I', data, 4)[0] != zlib.crc32(data[8:])):
        raise ValueError('Invalid EFI GOP route checksum or header')
    active, count = data[8:10]
    if not 1 <= active <= 16 or count != children or count > 16:
        raise ValueError('Invalid EFI GOP or child count')
    roles = ['ConOut', 'console_handle'] + [f'gop{i}' for i in range(active)] + [f'child{i}' for i in range(count)]
    pos, paths, handles = 10, {}, {}
    for role in roles:
        if pos + 4 > len(data):
            raise ValueError('Missing EFI GOP route')
        handle, state, size = struct.unpack_from('<BBH', data, pos)
        pos += 4
        if (size > 4096 or pos + size > len(data) or state > 2 or (state == 0) != bool(size)
                or (role == 'ConOut' and handle) or (role != 'ConOut' and state != 1 and not handle)
                or (role.startswith('gop') and not handle) or handle > len(roles) - 1):
            raise ValueError('Invalid EFI GOP route')
        raw = data[pos:pos + size]
        pos += size
        if handle and handles.setdefault(handle, (state, raw)) != (state, raw):
            raise ValueError('Inconsistent path on the same EFI handle')
        paths[role] = dict(handle=handle or None, state=('observed', 'absent', 'unavailable')[state],
                           instances=_instances(raw) if size else [])
    if pos != len(data):
        raise ValueError('Trailing EFI GOP route data')
    others = ['ConOut', 'console_handle'] + [f'child{i}' for i in range(count)]
    comparisons = {gop: {other: _compare(paths[gop], paths[other]) for other in others}
                   for gop in paths if gop.startswith('gop')}
    return dict(paths=paths, comparisons=comparisons)


def selected_branch(routes, raw):
    """Recompute the EFI selection from the same-boot rows, independent of handle order."""
    paths = routes['paths']
    matches = []
    for gop, others in routes['comparisons'].items():
        path = paths[gop]
        if path['state'] == 'absent' and path['handle'] == paths['console_handle']['handle']:
            continue
        if path['state'] != 'observed' or len(path['instances']) != 1:
            return 0
        if sum(row['relation'] == 'exact' for row in others['ConOut']) == 1:
            matches.append(gop)
    if len(matches) != 1:
        return 0
    gop = matches[0]
    branches = []
    for key, path in paths.items():
        if not key.startswith('child'):
            continue
        if path['state'] != 'observed' or len(path['instances']) != 1 or not path['instances'][0]:
            return 0
        if any(row['relation'] in ('exact', 'other-is-ancestor') for row in routes['comparisons'][gop][key]):
            branches.append(key)
    if len(branches) != 1:
        return 0
    return (zlib.crc32(raw[520:]) << 32) | ((int(gop[3:]) + 1) << 8) | (int(branches[0][5:]) + 1)


def verify_branch(routes, raw, log):
    expected = selected_branch(routes, raw)
    rows = re.findall(r'^intel-efi-display-branch: selected=([01]) token=(0x[0-9a-fA-F]+)\s*$', log, re.M)
    if len(rows) != 1 or (int(rows[0][0]), int(rows[0][1], 16)) != (bool(expected), expected):
        raise ValueError('EFI display branch differs from the kernel handoff')
    return expected


def _decode_progress(env, probe, release, nonce, *, peer=False):
    header = re.match(rb'SRVR-AIR-EFI-V1 ([0-9a-f]{16}) ([0-9a-f]{16})\n', probe)
    if len(probe) != 512 or not header or any(probe[header.end():64]):
        raise ValueError('Invalid EFI progress file')
    tag, token = (s.decode() for s in header.groups())
    rows = re.fullmatch(rb'# GRUB Environment Block\n((?:air_(?:release|nonce|state)=[a-z0-9-]+\n){3})#+', env)
    if not rows or len(env) != 1024:
        raise ValueError('Invalid GRUB progress file')
    fields = dict(line.split('=', 1) for line in rows[1].decode().splitlines())
    if tag != release or fields.get('air_release') != tag or fields.get('air_nonce') != token or (nonce and token != nonce):
        raise ValueError('Boot progress identity mismatch')
    state = fields.get('air_state')
    if state not in ('prepared','selected','loaded','load-failed','returned','start-failed'):
        raise ValueError('Unknown GRUB progress')
    if peer:
        entry, terminal = probe[64:128], probe[128:192]
        if any(entry) and entry != b'entered ok\n'.ljust(64, b'\0'):
            raise ValueError('Invalid EFI peer entry')
        progress = {'entered': True} if any(entry) else {}
        if any(terminal):
            row = re.fullmatch(rb'(display|topology|incumbent|tables|recheck|clone|publish) ([A-Za-z][A-Za-z0-9]*)\n\x00*', terminal)
            if not progress or not row or (row[2] == b'ok' and row[1] != b'publish'):
                raise ValueError('Invalid EFI peer outcome')
            progress.update(stage=row[1].decode(), outcome=row[2].decode())
        result = dict(release=tag, nonce=token, grub=state, probe=progress)
        samples = {}
        for name, offset in (('initial', 192), ('closing', 256)):
            block = probe[offset:offset+64]
            if not any(block):
                continue
            magic, count, *registers, reserved = struct.unpack('<4sIIIQQIIQQII', block)
            if (not progress or magic != b'PVT1' or reserved or not 1 <= count <= len(PEER_REGISTERS)
                    or any(registers[count:])):
                raise ValueError('Invalid EFI peer register sample')
            samples[name] = dict(zip(PEER_REGISTERS, registers[:count]))
        if samples:
            result['peer_registers'] = samples
        audits = {}
        for name, offset, descriptor_offset in (('initial', 320, 448), ('closing', 384, 480)):
            block = probe[offset:offset+64]
            descriptor = probe[descriptor_offset:descriptor_offset+32]
            if any(block):
                audits[name] = _decode_peer_audit(block, samples.get('initial', {}).get('root'))
            if any(descriptor):
                sample = audits.get(name)
                if sample is None or sample['state'] != 'outside':
                    raise ValueError('EFI peer descriptor has no refused table page')
                sample['descriptor'] = _decode_peer_descriptor(descriptor, sample['stopped_page'])
        if audits:
            result['peer_audit'] = audits
        return result
    progress = {}
    for i, stage in enumerate(STAGES, 1):
        block = probe[i*64:(i+1)*64]
        if any(block):
            row = re.fullmatch(stage.encode() + rb' ([0-9a-f]{16})\n\x00*', block)
            if not row:
                raise ValueError('Invalid EFI progress sequence')
            progress[stage] = int(row[1], 16)
    early = progress.get('entered') == 10
    order = ('entered', 'locate', 'allocate', 'capture', 'install') if early else STAGES
    if set(progress) != set(order[:len(progress)]):
        raise ValueError('Invalid EFI progress sequence')
    result = dict(release=tag, nonce=token, grub=state, probe=progress)
    if early and probe[384:448].startswith(b'refused '):
        error = re.fullmatch(rb'refused ([A-Za-z0-9_]+)\n\x00*', probe[384:448])
        if (not error or progress.get('capture', 0) >> 32 != 1 or
                'install' in progress or any(probe[448:])):
            raise ValueError('Invalid EFI survey refusal')
        result['refusal'] = error[1].decode('ascii')
        return result
    if any(probe[384:448]):
        if 'capture' not in progress:
            raise ValueError('Missing EFI capture for EG2 open receipt')
        for state in ('absent', 'unavailable'):
            if probe[384:448] == f'eg2-{state}\n'.encode().ljust(64, b'\0'):
                result['eg2_clients'] = dict(state=state)
                if any(probe[448:]):
                    raise ValueError('Unexpected EFI panel receipt')
                return result
        row = re.fullmatch(rb'eg2-open (\d{1,5}) (\d{1,5}) (\d{1,5}) (\d{1,5}) (\d{1,5})\n\x00*', probe[384:448])
        if not row:
            raise ValueError('Invalid EFI EG2 open receipt')
        entries, drivers, core, children, exclusive = map(int, row.groups())
        if entries > 65535 or core > drivers or drivers + children > entries or exclusive > entries:
            raise ValueError('Invalid EFI EG2 open counts')
        result['eg2_clients'] = dict(state='observed', entries=entries, drivers=drivers, core_drivers=core,
                                     children=children, exclusive=exclusive)
    if any(probe[448:]):
        clients = result.get('eg2_clients', {})
        if clients.get('state') != 'observed' or progress.get('capture') != (2 << 32 | 6):
            raise ValueError('Missing complete EFI capture for panel receipt')
        block = probe[448:]
        if block == b'panel-unavailable\n'.ljust(64, b'\0'):
            result['eg2_panel'] = dict(state='unavailable')
            return result
        row = re.fullmatch(rb'panel ([0-9a-f]{4}) ([0-9a-f]{4}) ([0-9a-f]{16}) ([01]) ([0-9a-f]{8})\n\x00*', block)
        if not row:
            raise ValueError('Invalid EFI panel receipt')
        gops, matches, path_hash, has_adr, adr = (int(v, 16) for v in row.groups())
        unique = matches.bit_count() == 1
        if (clients['children'] > 16 or gops >> clients['children'] or matches & ~gops
                or (not unique and (path_hash or has_adr)) or (adr and not has_adr)):
            raise ValueError('Inconsistent EFI panel child masks or identity')
        result['eg2_panel'] = dict(state='observed', gop_mask=gops, active_mask=matches,
                                   path_hash=f'{path_hash:016x}' if path_hash else None,
                                   acpi_adr=adr if has_adr else None)
    return result


def read(base, release, nonce=None, *, peer=False):
    return decode((base / GRUB).read_bytes(), (base / PROBE).read_bytes(), release, nonce, peer=peer)


def _decode_peer_audit(block, incumbent):
    (magic, state, pages, contexts, translated, passthrough, device_tlb, targets,
     digest, root, stopped_page, writer, bypass) = struct.unpack('<4s7I3Q2I', block)
    states = {1: 'unavailable', 2: 'complete', 3: 'outside', 4: 'format'}
    limit = 56
    if magic in (b'PVA2', b'PVA3'):
        states.update({5: 'budget', 6: 'changed'})
        limit = 128
    if magic == b'PVA3':
        states[7] = 'writer-budget'
    if (magic not in (b'PVA1', b'PVA2', b'PVA3') or state not in states or not incumbent or root != incumbent
            or pages > limit or contexts > 65536 or translated + passthrough != contexts
            or device_tlb > translated or targets > 7 or max(writer, bypass) > 65536
            or bool(writer) != bool(targets) or bool(bypass) != bool(passthrough)
            or (state == 2 and (not pages or stopped_page))
            or (state == 1 and (pages or contexts or stopped_page))
            or (state == 5 and (pages != limit or not stopped_page or stopped_page & 4095))
            or (state in (6, 7) and (not pages or not stopped_page or stopped_page & 4095))):
        raise ValueError('Invalid EFI peer table audit')
    result = dict(state=states[state], pages=pages, contexts=contexts, translated=translated,
                  passthrough=passthrough, device_tlb=device_tlb, targets=targets, digest=digest,
                  root=root, stopped_page=stopped_page, first_writer=writer-1 if writer else None,
                  first_passthrough=bypass-1 if bypass else None)
    if magic != b'PVA1':
        result['version'] = int(magic[-1:])
    return result


def _decode_peer_writers(block, sample):
    if len(block) != PEER_WRITERS.size:
        raise ValueError('Missing EFI peer writer receipt')
    magic, count, digest, *entries = PEER_WRITERS.unpack(block)
    if (magic != b'PVW1' or digest != sample['digest'] or count > min(PEER_WRITER_LIMIT, sample['translated'])
            or any(entries[count:]) or (sample['state'] == 'writer-budget' and
                                        (count != PEER_WRITER_LIMIT or sample['translated'] <= count))):
        raise ValueError('Invalid EFI peer writer receipt')
    rows = [dict(requester=value & 0xffff, targets=value >> 16) for value in entries[:count]]
    ids = [row['requester'] for row in rows]
    masks = [row['targets'] for row in rows]
    if (ids != sorted(set(ids)) or any(not 1 <= mask <= 7 for mask in masks)
            or reduce(or_, masks, 0) != sample['targets']
            or (ids[0] if ids else None) != sample['first_writer']):
        raise ValueError('Inconsistent EFI peer writer attribution')
    return rows


def _decode_peer_routes(block, audit):
    (magic, state, pci_ok, pages, dmar, digest, version, before, after,
     peer_valid, root, context, *words) = PEER_ROUTES.unpack(block)
    states = {1: 'unavailable', 2: 'disabled', 3: 'format', 4: 'root-refused',
              5: 'absent-bus', 6: 'context-refused', 7: 'observed', 8: 'changed', 9: 'budget'}
    required_pages = {1: 0, 2: 0, 4: 0, 5: 1, 6: 1, 7: 2}
    active = before & 0x80000000
    ids, peer, graphics = words[:8], words[8:24], words[24:40]
    if (magic != b'PVR1' or audit.get('version') != 3 or digest != audit.get('digest') or dmar != AIR_DMAR_HASH
            or state not in states or pci_ok > 0xff or peer_valid > 1 or pages > 2 or audit['pages'] + pages > 128
            or (state in required_pages and pages != required_pages[state])
            or any(value for i, value in enumerate(ids) if not pci_ok & (1 << i))
            or (not peer_valid and any(peer)) or (pages < 2 and any(graphics))
            or (state not in (1, 8) and before != after)
            or (state == 2 and (active or context or version != 0x10))
            or (state in (4, 5, 6, 7, 9) and (not active or version != 0x10 or not root or root & 4095))
            or (state in (6, 7) and (not context or context & 4095 or context == root))
            or (state == 9 and audit['pages'] + pages != 128)):
        raise ValueError('Invalid EFI requester routing receipt')
    return dict(state=states[state], dmar_hash=dmar, audit_digest=digest, extra_pages=pages,
                graphics_unit=0xfed90000, graphics_scope=0x0010, peer_unit=0xfed91000, peer_include_all=True,
                graphics_version=version, graphics_before=before, graphics_after=after, graphics_root=root,
                graphics_context=context,
                pci_ids=[value if pci_ok & (1 << i) else None for i, value in enumerate(ids)],
                peer_context=[peer[i:i+2] for i in range(0, 16, 2)] if peer_valid else None,
                graphics_slot=[graphics[i:i+2] for i in range(0, 16, 2)] if pages == 2 else None)


def _decode_peer_descriptor(block, page):
    magic, kind, begin, end, attributes = struct.unpack('<4sI3Q', block)
    if magic != b'PVD1':
        raise ValueError('Invalid EFI peer descriptor')
    if kind in (0xffffffff, 0xfffffffe):
        if begin or end or attributes:
            raise ValueError('Invalid EFI peer descriptor refusal')
        return dict(state='missing' if kind == 0xffffffff else 'ambiguous')
    if page & 4095 or begin & 4095 or end & 4095 or not begin <= page < page + 4096 <= end:
        raise ValueError('EFI peer descriptor does not cover the refused page')
    return dict(state='observed', type=kind, begin=begin, end=end, attributes=attributes)


def _decode_peer_lifetime(block, audit, irta):
    magic, low, high, begin, end, attrs, digest, kind, writable, pages = PEER_LIFETIME.unpack(block)
    sample = dict(low=low, high=high, writable=writable, pages=pages, digest=digest,
                  irta_begin=begin, irta_end=end, irta_attrs=attrs, efi_type=kind)
    if (magic != b'AIRLIF01' or any(block[-4:]) or audit.get('state') != 'complete'
            or audit.get('version') != 3 or audit.get('passthrough') or audit.get('device_tlb')
            or (digest, pages) != (audit['digest'], audit['pages'])):
        raise ValueError('Invalid EFI table lifetime receipt')
    validate_peer_lifetime(sample, irta)
    return sample


def validate_peer_lifetime(sample, irta):
    low, high, writable, pages, digest, begin, end, attrs, kind = (
        sample[key] for key in ('low', 'high', 'writable', 'pages', 'digest', 'irta_begin', 'irta_end', 'irta_attrs', 'efi_type'))
    size = 128 * 4096
    page = irta & ~4095
    present = bool(low) | (bool(high) << 1)
    if (not page or irta & 4095 != 7 or not 0 < pages <= 128 or not digest
            or writable & ~(present | 4) or (low | high) & 4095 or low > 0x40000000 - size
            or high > 0x80000000 - size or (low and high and low < high + size and high < low + size)
            or kind > 0xffffffff or (kind >= 0xfffffffe and (begin or end or attrs))
            or (kind < 0xfffffffe and ((begin | end) & 4095 or not begin <= page < page + 4096 <= end))):
        raise ValueError('Invalid EFI table lifetime ranges')
    return present


def check_reseed(base):
    """Recognize installer seeds and extended EFI receipts written during boot."""
    env = None
    for name, prefix, minimum, maximum in (
            (GRUB, b'# GRUB Environment Block\nair_release=', 1024, 1024),
            (PROBE, HEADER, 512, 512 + 10 + 34 * (4 + 4096))):
        path = base / name
        if path.is_symlink():
            raise ValueError(f'Unrecognized EFI diagnostic file: {path}')
        if not path.exists():
            continue
        if not path.is_file() or not minimum <= path.stat().st_size <= maximum:
            raise ValueError(f'Unrecognized EFI diagnostic file: {path}')
        data = path.read_bytes()
        if not data.startswith(prefix):
            raise ValueError(f'Unrecognized EFI diagnostic file: {path}')
        if name == GRUB:
            env = data
        elif len(data) > minimum:
            tag = re.match(HEADER + rb'([0-9a-f]{16}) ', data)
            if not tag or env is None:
                raise ValueError('Missing EFI identity for extended receipt')
            decode(env, data, tag[1].decode('ascii'), peer=data[512:516] != b'GOP1')
