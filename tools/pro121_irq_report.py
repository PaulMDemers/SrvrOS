"""Decode sequential Broadwell observations without claiming interrupt delivery."""
import re

FIELDS = ('imr', 'iir', 'isr', 'misc_imr', 'misc_iir', 'ier', 'master',
          'status', 'perf', 'cmd', 'pin', 'msi')
EVENTS = ('pre_entry', 'post_exit', 'error')
MISC = 1 << 19
FULL = 0xffffffff


def events(bits):
    return [name for i, name in enumerate(EVENTS) if bits & (1 << i)]


def decode_irq(rows, observed, samples):
    if len(rows) != 4 or len(samples) != 2:
        raise ValueError('missing interrupt brackets')
    last = observed
    sets = []
    states = []
    for i, row in enumerate(rows):
        pattern = rf'pro121-irq: n={i} begin=(\d+) end=(\d+)' + ''.join(
            rf' {field}=(\d+)' for field in FIELDS)
        match = re.fullmatch(pattern, row)
        if not match:
            raise ValueError('unexpected interrupt record')
        begin, end, *values = map(int, match.groups())
        if not last < begin < end < 2**64:
            raise ValueError('interrupt sample order')
        last = end
        raw = dict(zip(FIELDS, values))
        if any(v > FULL or (v == FULL and k not in ('imr', 'misc_imr')) for k, v in raw.items()):
            raise ValueError('invalid interrupt register')
        if raw['cmd'] & 0x10ffff != 0x100007 or raw['msi'] & 255 != 5:
            raise ValueError('PCI binding')
        unknown = [k for k in ('imr', 'misc_imr') if raw[k] == FULL]
        states.append(raw['status'])
        if i % 2 == 0:
            sample = samples[i//2]
            if not last < sample['begin'] < sample['end']:
                raise ValueError('missing leading interrupt bracket')
            last = sample['end']
            states.append(sample['raw']['status'])
        sets.append(dict(begin=begin, end=end, raw=raw, unknown_masks=unknown,
                         masked=None if 'imr' in unknown else events(raw['imr']),
                         pending=events(raw['iir']), misc_level=bool(raw['isr'] & MISC),
                         misc_masked=None if 'misc_imr' in unknown else bool(raw['misc_imr'] & MISC),
                         misc_pending=bool(raw['misc_iir'] & MISC), misc_enabled=bool(raw['ier'] & MISC),
                         master_enabled=bool(raw['master'] >> 31),
                         master_misc_pending=bool(raw['master'] & (1 << 22)),
                         msi_enabled=bool(raw['msi'] & (1 << 16)), intx_pin=(raw['pin'] >> 8) & 255,
                         pci_line=raw['pin'] & 255, pci_interrupt_status=bool(raw['cmd'] & (1 << 19)),
                         perf_ms=raw['perf'] if raw['perf'] < 1 << 24 else None))
    changed = [k for k in FIELDS if len({s['raw'][k] for s in sets}) > 1]
    return dict(snapshots=sets, changed=changed, status_words=states,
                entry_counts=[(w >> 16) & 15 for w in states],
                psr_states=[w >> 29 for w in states], delivery_verified=False)
