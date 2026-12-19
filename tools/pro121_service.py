"""Decode post-run yield groups and check the automatic framebuffer budget."""
import re

ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_'


def unpack(text):
    previous = tag = index = 0
    for line in text.splitlines():
        if line.startswith('pro121-yield:'):
            raise ValueError('mixed yield encodings')
        if not line.startswith('pro121-y:'):
            continue
        m = re.fullmatch(r'pro121-y: (\d+) ([A-Za-z0-9_-]{1,364})', line)
        if not m or int(m[1]) != index or index % 4:
            raise ValueError('invalid yield group')
        values = []
        value = shift = 0
        for ch in m[2]:
            n = ALPHABET.index(ch)
            value |= (n & 31) << shift
            if n >= 32:
                shift += 5
                if shift > 60:
                    raise ValueError('oversize yield number')
            else:
                if (shift and not n) or value >= 2**64:
                    raise ValueError('invalid yield number')
                values.append(value)
                value = shift = 0
        if shift or len(values) not in (7, 14, 21, 28):
            raise ValueError('truncated yield group')
        for i in range(0, len(values), 7):
            site, kind, delta, width, irq, switches, ticks = values[i:i+7]
            tag = site or tag
            start = previous + delta
            previous = start + width
            if not tag or not delta or not width or previous >= 2**64 or index >= 4096:
                raise ValueError('invalid packed yield')
            yield [index, tag, kind, start, width, irq, switches, ticks]
            index += 1


def verify(text, cost):
    from pro121_callers import rows
    frames = list(rows(text, 'pro121-frame:', 13))
    slices = list(rows(text, 'pro121-slice:', 6))
    if (not frames or len(frames) != len(slices) or
            list(rows(text, 'pro121-service:', 4)) != [[1, 250, 4000, len(frames)]]):
        raise ValueError('missing framebuffer service coverage')
    yields = []
    for raw, sample in zip(unpack(text), cost['yields'], strict=True):
        if sample['graphics'] == 'framebuffer':
            if sample['caller'] != 'syscall_gfx_blit_copy':
                raise ValueError('unexpected framebuffer checkpoint caller')
            yields.append((raw[3], raw[3]+raw[4]))
    active = checks = count = peak = 0
    for i, (frame, row) in enumerate(zip(frames, slices)):
        index, enabled, points, n, low, high = row
        _, start, end, held, depth, _, _, expected = frame[:8]
        if index != i or enabled not in (0, 1) or (not enabled and any(row[2:])):
            raise ValueError('invalid service row')
        if not enabled:
            continue
        if (held != 1 or depth != 1 or points != expected or not points or n > points or
                (n and not 250 <= low <= high) or (not n and (low or high >= 250))):
            raise ValueError('inconsistent checkpoint threshold')
        if n != sum(start < begin < finish < end for begin, finish in yields):
            raise ValueError('framebuffer yield outside copy')
        active += 1
        checks += points
        count += n
        peak = max(peak, high)
    if (not slices[0][1] or not slices[0][3] or count != len(yields) or
            count != cost['graphics']['framebuffer']['existing']):
        raise ValueError('missing or unattributed framebuffer service')
    return dict(budget_us=250, active_frames=active, frames=len(frames), checks=checks,
                yields=count, initial_yields=slices[0][3], max_checkpoint_elapsed_us=peak)


def check_receipts(end, read):
    names = re.findall(rb'^workspace-log: snapshot=(\S+) ', end, re.M)
    expected = [b'boot.log', b'session-a.log', b'exit.log']
    if len(names) == 4:
        expected.insert(2, b'session-b.log')
    if names != expected or end.count(b'tail_limit=131072') != len(expected):
        raise ValueError('missing or unexpected snapshot')
    last = b''
    for i, name in enumerate(names):
        data = read(name.decode())
        if (not len(last) < len(data) <= 131072 or not data.startswith(last)
                or data.count(b'tail_limit=131072') != i+1):
            raise ValueError('inconsistent cumulative snapshot')
        last = data
    if last != end:
        raise ValueError('exit receipt changed')
    return len(names)


def check_repeats(text, copies, trials):
    """Account for every repeat, including synchronous foreign-owner copies."""
    from pro121_callers import rows
    frames = list(rows(text, 'pro121-frame:', 13))
    slices = list(rows(text, 'pro121-slice:', 6))
    refs = list(rows(text, 'pro121-ref:', 4))
    _, low, origin, high = refs[0]
    _, left, end, right = refs[-1]
    scale = 2*(end-origin)/(left+right-low-high)
    if len(copies) != 16 or len(trials) != 12:
        raise ValueError('missing repeats')
    fallback = []
    for i, c in enumerate(copies):
        matches = [f for f in frames if c['begin'] <= origin+(f[1]+f[2]-low-high)*scale/2 <= c['end']]
        if len(matches) != 1:
            raise ValueError('ambiguous repeat')
        idx, _, _, held, depth, owner, call, points = matches[0][:8]
        if i >= 4 and trials[i-4]['frame'] != idx:
            raise ValueError('worker frame mismatch')
        active, checks, yields = slices[idx][1:4]
        if held:
            if (active, depth, checks, points) != (1, 1, 267, 267) or not yields or not c['yields']['count']:
                raise ValueError('missing service in owned repeat')
        else:
            if (i < 4 or not trials[i-4]['worker_owner'] or not depth or not owner or call != 33
                    or active or points or checks or yields or c['yields']['count']):
                raise ValueError('unverified foreign fallback')
            fallback.append(i)
    return dict(serviced=16-len(fallback), worker_fallback=fallback)


def surface_service(text, cost):
    """Qualify the single Help surface readback against its actual yield sites."""
    from pro121_callers import rows
    samples = list(rows(text, 'pro121-readback:', 12))
    if list(rows(text, 'pro121-surface:', 4)) != [[1, 250, 1, 0]] or len(samples) != 1:
        raise ValueError('missing or ambiguous surface trial')
    index, start, end, held, depth, points, failed, active, checks, n, low, high = samples[0]
    refs = list(rows(text, 'pro121-ref:', 4))
    if (not refs[0][3] < start < end < refs[-1][1] or
            (index, held, depth, failed, active) != (0, 1, 1, 0, 1) or
            checks != points or points != 108 or not 0 < n <= checks or
            not 250 <= low <= high < 2**64):
        raise ValueError('unqualified desktop surface window')
    group = cost['graphics']['surface_copy']
    if (group['points'], group['existing'], group['pieces']) != (points, n, n+1):
        raise ValueError('surface window totals disagree')
    mhz = cost['report']['tick']['tsc']['mhz']
    gaps, durations = [], []
    previous = start
    for raw, sample in zip(unpack(text), cost['yields'], strict=True):
        begin, finish = raw[3], raw[3]+raw[4]
        inside = start < begin < finish < end
        if inside != (sample['graphics'] == 'surface_copy'):
            raise ValueError('yield attribution mismatch')
        if inside:
            if sample['caller'] != 'syscall_gui_surface_copy' or begin <= previous:
                raise ValueError('unexpected surface checkpoint')
            gaps.append((begin-previous)/mhz)
            durations.append((finish-begin)/mhz)
            previous = finish
    if len(durations) != n:
        raise ValueError('missing surface yields')
    gaps.append((end-previous)/mhz)
    return dict(budget_us=250, checks=checks, yields=n, min_trigger_us=low,
                max_checkpoint_us=high, elapsed_us=(end-start)/mhz,
                yield_us=sum(durations), longest_between_yields_us=max(gaps),
                nominal_overlaps=group['overlaps'], max_remaining_us=group['max_remaining_us'])
