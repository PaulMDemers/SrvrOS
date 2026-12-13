"""Replay the powered Gen8 software park observation, including rollback."""
import base64
import re
import struct

from intel_gt_bootstrap import fields

AUTO = 0x90040000
PARK = 4 << 16
RC1E = 2 << 16
GAM = 0x5f
RESET_REASONS = 0xff00
RESET_ACKS = 0xdf4
RC1E_VERSIONS = ('intel-park: v=10 ', 'intel-park: v=11 ', 'intel-park: v=12 ')
TIMING_FILE = 'park-timing.log'
TIMING_PREFIXES = (b'laptop-capture: boot options=', b'intel-park-forcewake: ', b'intel-park: ',
                   b'intel-park-rc6: ', b'laptop-capture: completed=', b'intel-park-rc6-clock: ',
                   b'intel-park-rewake: ', b'intel-park-guard: ', b'intel-park-vcs1: ', b'intel-park-edge: ',
                   b'intel-park-rc1e: ', b'intel-park-upper: ', b'intel-park-upper-sample: ',
                   b'intel-park-dma: ')

DMA_CHECKS = ('binding', 'entry_clock', 'park_state', 'owner', 'hda_hold', 'writer_pin', 'remapper_alias',
              'upper_alias', 'wake_aliases', 'pipe_a', 'pci_bus_master', 'smi', 'forcewake', 'rc6',
              'idle_policy', 'exit_clock', 'initial_ack')
DMA_PATHS = ('enter', 'guard', 'read', 'write', 'close')
DMA_AWAKE_CORE = (0x40800300, 0x40800000)
DMA_CORE_LIVE_BITS = (1 << 31) | (1 << 30) | (0xff << 8)


def dma_core_awake(core, version):
    if version == 3:
        return core in DMA_AWAKE_CORE
    return core & ~DMA_CORE_LIVE_BITS == 1 << 23

def verify_timing_file(timing, exit_log):
    rows = [row for row in exit_log.splitlines(keepends=True) if row.startswith(TIMING_PREFIXES)]
    counts = [sum(row.startswith(prefix) for row in rows) for prefix in TIMING_PREFIXES]
    edge = any(row.startswith((b'intel-park: v=9 ', b'intel-park: v=15 ')) for row in rows)
    drain = any(row.startswith((b'intel-park: v=14 ', b'intel-park: v=15 ')) for row in rows)
    upper = drain or any(row.startswith(b'intel-park: v=13 ') for row in rows)
    rc1e_prefixes = tuple(prefix.encode() for prefix in RC1E_VERSIONS)
    rc1e = any(row.startswith(rc1e_prefixes) for row in rows)
    vcs1 = upper or edge or any(row.startswith(b'intel-park: v=8 ') for row in rows)
    scoped = vcs1 or any(row.startswith(b'intel-park: v=7 ') for row in rows)
    detailed = scoped or any(row.startswith(b'intel-park: v=6 ') for row in rows)
    if (not all(counts[i] == 1 for i in (0, 1, 2, 4)) or counts[3] > 2 or
            counts[5] > (2 if detailed else 0) or counts[6] != int(detailed) or counts[7] != int(scoped) or
            counts[8] != int(vcs1) or counts[9] != int(edge) or counts[10] != int(rc1e) or
            counts[11] != int(upper) or counts[12] != (counts[3] if upper else 0) or counts[13] != int(drain) or
            not 0 < len(timing) <= (3072 if upper else 2304 if edge else 2048) or timing != b''.join(rows)):
        raise ValueError('Park timing file differs from full exit report')


def require(value):
    if not value:
        raise ValueError('Invalid software park evidence')


def upper_result(lines, cold, summary, backing_guard):
    rows = [line for line in lines if line.startswith('intel-park-upper: ')]
    require(len(rows) == 1)
    record = fields(rows[0], 'intel-park-upper:', ('v', 'mapped', 'retired', 'expected', 'samples'), ('expected',))
    points = [fields(line, 'intel-park-upper-sample:', ('v', 'n', 'core_after', 'pte', 'high_again'),
                     ('core_after', 'pte', 'high_again'))
              for line in lines if line.startswith('intel-park-upper-sample: ')]
    require(record['samples'] == len(points) == len(cold['samples']) <= 2 and
            0 <= record['retired'] <= record['mapped'] <= 1 and
            (not summary['returned'] or record['retired'] == record['mapped']) and
            (not record['mapped'] or record['expected'] & 1 and
             record['expected'] & 0x000000fffffff000 == backing_guard.get('physical')) and
            (not points or record['mapped']))
    require([p['n'] for p in points] == list(range(len(points))) and
            all(p['core_after'] <= 0xffffffff and p['high_again'] <= 0xffffffff for p in points))
    matched = all(p['pte'] == record['expected'] and p['high_again'] == p['pte'] >> 32
                  and p['core_after'] != 0xffffffff for p in points)
    sampled = len(points) == 2 and matched
    require(not summary['sampled'] or sampled)
    complete = record['retired'] == 1 and sampled
    return dict(summary=record, points=points, complete=complete,
                all_samples_rc6=complete and all(
                    (p['core_after'] & 7) == (q['core'] & 7) == 3 for p, q in zip(points, cold['samples'])))


def park_dma_result(lines, summary, cold, upper):
    rows = [line for line in lines if line.startswith('intel-park-dma: ')]
    require(len(rows) == 1)
    match = re.match(r'intel-park-dma: v=([1-4]) ', rows[0])
    require(match)
    version = int(match[1])
    refusal_keys = ('check', 'path', 'offset', 'at', 'observed') if version >= 2 else ()
    core_keys = ('before_core', 'awake_core', 'awake_at', 'after_core') if version >= 3 else ()
    record = fields(rows[0], 'intel-park-dma:', (
        'v', 'mapped', 'retired', 'complete', 'reason', 'uncertain', 'begin', 'end', 'reads', 'guards',
        'polls', 'attempts', 'writes', 'initial', 'final', 'control0', 'control1', *refusal_keys, *core_keys,
    ), ('initial', 'final', 'control0', 'control1', 'offset', 'observed',
        'before_core', 'awake_core', 'after_core'), versions=(version,))
    refusal = None
    if refusal_keys:
        check, path, offset, at, observed = (record[k] for k in refusal_keys)
        if check:
            require(1 <= check <= (len(DMA_CHECKS) if version >= 3 else 16) and
                    1 <= path <= len(DMA_PATHS) and record['mapped'])
            require(path == 3 and offset % 4 == 0 and offset <= 0x50c or
                    path == 4 and offset == 0x50c or path in (1, 2, 5) and offset == 0)
            require(not summary['sampled'] and (not record['complete'] or path == 5))
            refusal = dict(check=DMA_CHECKS[check-1], path=DMA_PATHS[path-1],
                           offset=offset, at=at, observed=observed)
        else:
            require(not (path or offset or at or observed))
    require(0 <= record['retired'] <= record['mapped'] <= 1 and 0 <= record['complete'] <= 1 and
            0 <= record['writes'] <= record['attempts'] <= 1 and 0 <= record['uncertain'] <= 1 and
            0 <= record['polls'] <= 256 and
            (not summary['returned'] or record['mapped'] == record['retired']) and
            (not record['mapped'] or record['control0'] == 0xc5280000) and
            (not record['retired'] or not record['uncertain'] and
             (record['complete'] or not record['writes'])))
    samples = cold['samples']
    if record['begin']:
        require(samples and record['mapped'] and
                samples[0]['end'] <= record['begin'] < summary['poll_origin_us'] + 10000)
    if record['complete']:
        polls = record['polls']
        require(record['mapped'] and record['begin'] < record['end'] <= summary['poll_origin_us'] + 10000 and
                not record['reason'] and not record['uncertain'] and
                record['writes'] == record['attempts'] == 1 and polls and
                record['reads'] == 43 + 7 * polls and record['guards'] == 45 + 8 * polls and
                record['initial'] in (0x0200000000000000, 0x1203000000000000) and
                record['final'] == 0x1203000000000000)
        if len(samples) == 2:
            require(record['end'] <= samples[1]['begin'])
    else:
        require(not record['end'])
    restored = bool(record['complete'] and record['retired'] and record['control1'] == record['control0'])
    require(not summary['sampled'] or record['complete'] and (restored or not summary['returned']))
    awake_at = record.get('awake_at', 0)
    if core_keys:
        before, awake, after = (record[k] for k in ('before_core', 'awake_core', 'after_core'))
        require(max(before, awake, after) <= 0xffffffff and
                (not before or record['attempts'] and before & 7 == 3) and
                (not record['writes'] or before and samples and upper['points'] and
                 record['initial'] == 0x0200000000000000 and
                 samples[0]['core'] & 7 == upper['points'][0]['core_after'] & 7 == 3) and
                (not after or record['writes'] and (after & 7 == 3 or dma_core_awake(after, version))) and
                (not dma_core_awake(after, version) or awake_at) and
                (not record['complete'] or after) and bool(awake_at) == bool(awake))
        if awake_at:
            limit = samples[1]['begin'] if len(samples) == 2 else summary['poll_origin_us'] + 10000
            require(record['writes'] and after and dma_core_awake(awake, version) and
                    record['begin'] <= awake_at <= limit)
    bracketed = bool(restored and upper['all_samples_rc6'] and cold['residency_delta_mod32'] and not awake_at)
    return dict(summary=record, refusal=refusal, restored=restored,
                bracketed=bracketed,
                acknowledged_under_hold=bool(restored and upper['complete']) if core_keys else bracketed)


def arbiter(words, opened, strict_reset=False):
    request, response, reset = words
    reasons = RESET_REASONS if opened or strict_reset else 0x8000
    acknowledgements = RESET_ACKS if strict_reset else 0x400
    return (request & GAM == response & GAM == (GAM if opened else 0)
            and not request & reasons and not reset & acknowledgements)


def open_frame(w, strict_reset):
    return (arbiter(w[:3], True, strict_reset) and arbiter(w[-3:], True, strict_reset)
            and all(v & 0x30 == 0x10 for v in w[3:8])
            and all(v & 0x10 for v in (w[8], w[9], w[11])) and not w[10] & 3)


def held_frame(w, strict_reset):
    return (arbiter(w[:3], False, strict_reset) and arbiter(w[-3:], False, strict_reset)
            and all(not v & 0xff0000 for v in w[3:7]) and all(v & 0x31 == 0x20 for v in w[7:12])
            and not (w[12] | w[14] | w[16]) & 0x11 and w[13] & 1 and not w[15] & 2)

def cold_park_clocks(lines, origin, wake, samples, drain_edge):
    deadline = origin + 10000
    attempts = []
    for line in lines:
        if not line.startswith('intel-park-rc6-clock: '):
            continue
        t = fields(line, 'intel-park-rc6-clock:', ('v', 'n', 'begin', 'entered', 'read', 'end', 'failure'))
        n, begin, entry, read, end, failure = (t[k] for k in ('n', 'begin', 'entered', 'read', 'end', 'failure'))
        require(n == len(attempts) < 2 and 0 <= failure <= 6 and
                0 < wake['guard_exit_us'] <= deadline and (not n or attempts[-1]['failure'] == 0))
        earliest = origin if drain_edge else origin + 5000
        require(not n or begin >= max(attempts[-1]['end'], earliest) or failure == 1)
        if failure == 1:
            require((begin < wake['guard_exit_us'] or begin >= deadline) and not (entry or read or end))
        else:
            require(wake['guard_exit_us'] <= begin < deadline)
            if failure == 2:
                require(not (entry or read or end))
            elif failure == 3:
                require((entry < begin or entry >= deadline) and not (read or end))
            else:
                require(begin <= entry < deadline)
                if failure in (4, 5):
                    require(not end and (failure == 4 or read >= entry))
                else:
                    require(entry <= read)
                    valid_exit = read <= end and begin < end <= deadline
                    require(valid_exit == (failure == 0))
                    if valid_exit:
                        require(n < len(samples) and (begin, end) == (samples[n]['begin'], samples[n]['end']))
        attempts.append(t)
    require(bool(attempts) == (0 < wake['guard_exit_us'] <= deadline) and
            sum(not t['failure'] for t in attempts) == len(samples))
    rows = [line for line in lines if line.startswith('intel-park-rewake: ')]
    require(len(rows) == 1)
    keys = ('write_enter', 'write_exit', 'ack_c0', 'close', 'stop')
    rewake = fields(rows[0], 'intel-park-rewake:', ('v', *keys))
    enter, written, awake, close, stop = (rewake[k] for k in keys)
    ordered = [value for value in (enter, written, awake, close, stop) if value]
    require(not ordered or (0 < wake['guard_exit_us'] <= ordered[0] and ordered == sorted(ordered) and stop))
    require(bool(enter) == (wake['attempted'] == 2) and (not written or (enter and wake['writes'] == 2)) and
            (not awake or written) and (not close or (awake and stop == close)) and close == wake['rewake_us'])
    require(not enter or (attempts and max(samples[-1]['end'] if samples else 0, wake['guard_exit_us']) <= enter))
    return attempts, rewake


def cold_park_result(lines, origin, timed, detailed, drain_edge=False):
    samples = []
    for line in lines:
        if line.startswith('intel-park-rc6:'):
            row = fields(line, 'intel-park-rc6:', ('v', 'n', 'begin', 'end', 'core', 'residency'),
                         ('core', 'residency'))
            require(row['n'] == len(samples) < 2 and 0 < origin <= row['begin'] < row['end'] <= origin + 10000
                    and max(row['residency'], row['core']) < 0xffffffff)
            samples.append(row)
    headers = [line for line in lines if line.startswith('intel-park-forcewake:')]
    require(len(headers) == 1)
    stamps = ('write_enter_us', 'store_us', 'write_exit_us', 'ack_clear_us', 'guard_exit_us', 'stop_us') if timed else ()
    wake = fields(headers[0], 'intel-park-forcewake:', ('v', 'attempted', 'writes', 'rewake_us', *stamps),
                  versions=(2,) if timed else (1,))
    require(0 <= wake['writes'] <= wake['attempted'] <= 2)
    if samples:
        require(wake['writes'] >= 1)
    if len(samples) == 2:
        require(samples[0]['end'] <= samples[1]['begin'] and
                (drain_edge or samples[1]['begin'] >= origin + 5000))
    if wake['rewake_us']:
        require(wake['writes'] == 2 and 0 < origin <= wake['rewake_us'])
        if samples:
            require(samples[-1]['end'] <= wake['rewake_us'])
    delta = ((samples[1]['residency'] - samples[0]['residency']) & 0xffffffff) if len(samples) == 2 else None
    result = dict(wake=wake, samples=samples, residency_delta_mod32=delta)
    if timed:
        enter, store, written, clear, closed, stop = (wake[key] for key in stamps)
        ordered = [stamp for stamp in (enter, store, written, clear, closed, stop) if stamp]
        require(not ordered or (0 < origin <= ordered[0] and ordered == sorted(ordered) and stop))
        require(bool(enter) == bool(wake['attempted']) and (not store or enter) and
                (not written or (store and wake['writes'])) and (not clear or written) and
                (not closed or (clear and stop == closed)))
        deadline = origin + 10000
        if samples or wake['rewake_us']:
            require(0 < closed <= deadline and (not samples or closed <= samples[0]['begin']))
        if stop >= deadline:
            result['deadline_phase'] = ('release_write' if written >= deadline else
                                        'ack_sampling' if not clear or clear > deadline else
                                        'closing_guard' if closed > deadline else None)
    if detailed:
        result['sample_clocks'], result['rewake'] = cold_park_clocks(lines, origin, wake, samples, drain_edge)
    return result


def park_guard_result(line, origin, cold):
    guard = fields(line, 'intel-park-guard:', ('v', 'entry', 'release', 'rewake', 'live', 'fallback'))
    entry, release, rewake, live, fallback = (guard[k] for k in ('entry', 'release', 'rewake', 'live', 'fallback'))
    wake = cold['wake']
    restored = cold['rewake']
    require((not entry or 0 < origin <= entry) and fallback <= live + 1 and live <= 2 * 4096 + 20)
    if wake['attempted'] or live or fallback:
        require(0 < entry < origin + 10000)
    if wake['write_enter_us']:
        require(entry <= wake['write_enter_us'])
    if release:
        require(0 < entry <= wake['ack_clear_us'] <= release and live >= 1)
    if wake['guard_exit_us']:
        require(0 < release <= wake['guard_exit_us'])
    if rewake:
        require(0 < release <= restored['ack_c0'] <= rewake and live >= 2)
    if restored['close']:
        require(0 < rewake <= restored['close'])
        if restored['close'] <= origin + 10000:
            require(not fallback)
    return guard


def park_vcs1_result(line, summary, frames, policy):
    record = fields(line, 'intel-park-vcs1:', ('v', 'apply', 'restore', 'saved', 'set', 'at_return', 'returned'))
    apply, restore, saved, set_to, at_return, returned = (record[k] for k in
        ('apply', 'restore', 'saved', 'set', 'at_return', 'returned'))
    require(all(0 <= value <= 0xffffffff for value in (saved, set_to, at_return, returned)))
    if not apply:
        require(not (restore or saved or set_to or at_return or returned or summary['attempts']))
        return record
    require(policy and tuple(policy[0][key] for key in ('rcs', 'vcs0', 'vecs', 'vcs1', 'bcs')) == (10, 10, 10, 64, 10))
    require(frames and 0 < frames[0]['end'] <= apply and saved == 64)
    if summary['poll_origin_us']:
        require(apply <= summary['poll_origin_us'] and set_to == 10)
    if restore:
        require(max(frames[-1]['end'], apply) <= restore and returned == saved)
    if summary['returned']:
        require(restore and (not summary['returned_us'] or restore <= summary['returned_us']))
    return record


def park_edge_result(line, origin, cold):
    match = re.fullmatch(r'intel-park-edge: v=1 begin=(\d+) end=(\d+) words=(0|13) data=(\S*)', line)
    require(match)
    begin, end, count = map(int, match.groups()[:3])
    data = base64.b64decode(match[4], validate=True)
    require(len(data) == 4 * count and bool(end) == bool(count))
    ack = cold['rewake']['ack_c0']
    require(not begin or (0 < origin <= ack <= begin))
    words = list(struct.unpack(f'<{count}I', data))
    if count:
        require(0 < begin < end <= min(ack + 250, origin + 10000, cold['guard']['rewake']) and
                0xffffffff not in words)
    return dict(begin=begin, end=end, words=words, complete=bool(count))


def park_result(text, cold, change, timing, wake_complete, flush, backing_guard):
    lines = text.splitlines()
    headers = [l for l in lines if l.startswith('intel-park:')]
    require(len(headers) == 1)
    regs = ('ctl', 'target', 'set_ctl', 'set_target', 'final_ctl', 'final_target', 'restore_ctl', 'restore_target')
    counts = ('attempts', 'returns', 'opened', 'unmapped', 'sampled', 'held', 'reopened', 'returned')
    ordered_l3 = headers[0].startswith(RC1E_VERSIONS[2])
    strict_reset = headers[0].startswith(RC1E_VERSIONS[1:])
    rc1e_trial = headers[0].startswith(RC1E_VERSIONS)
    drain_edge = headers[0].startswith('intel-park: v=15 ')
    dma_trial = drain_edge or headers[0].startswith('intel-park: v=14 ')
    upper_trial = dma_trial or headers[0].startswith('intel-park: v=13 ')
    edge_trial = drain_edge or headers[0].startswith('intel-park: v=9 ')
    vcs1_trial = upper_trial or edge_trial or headers[0].startswith('intel-park: v=8 ')
    scoped = vcs1_trial or headers[0].startswith('intel-park: v=7 ')
    detailed = scoped or headers[0].startswith('intel-park: v=6 ')
    timed = detailed or headers[0].startswith('intel-park: v=5 ')
    cold_trial = timed or headers[0].startswith('intel-park: v=4 ')
    spaced = rc1e_trial or cold_trial or headers[0].startswith('intel-park: v=3 ')
    pre_reset = spaced or headers[0].startswith('intel-park: v=2 ')
    panel = ('plane', 'surface', 'live') if pre_reset else ()
    stamps = ('returned_us', 'prepare_us', 'smi_checks', 'smi_last', 'panel_checks') if pre_reset else ()
    if spaced:
        stamps = ('poll_origin_us', *stamps)
    version = 15 if drain_edge else 14 if dma_trial else 13 if upper_trial else 12 if ordered_l3 else 11 if strict_reset else 10 if rc1e_trial else 9 if edge_trial else 8 if vcs1_trial else 7 if scoped else 6 if detailed else 5 if timed else 4 if cold_trial else 3 if spaced else 2 if pre_reset else 1
    h = fields(headers[0], 'intel-park:', ('v', *stamps, *panel, *counts, *regs), (*regs, *panel), versions=(version,))
    require(h['returns'] <= h['attempts'] <= 2 and h['unmapped'] <= h['opened'] <= 1 and
            max(h['sampled'], h['reopened'], h['returned']) <= 1 and h['held'] <= 2)
    frames = []
    previous = 0
    for line in lines:
        if not line.startswith('intel-park-frame:'):
            continue
        m = re.fullmatch(r'intel-park-frame: v=1 n=(\d+) op=([0-3]) begin=(\d+) end=(\d+) words=(\d+) data=(\S*)', line)
        require(m)
        n, op, begin, end, size = map(int, m.groups()[:5])
        raw = base64.b64decode(m[6], validate=True)
        require(n == len(frames) < 12 and size <= (15, 25 if ordered_l3 else 16, 20, 15)[op] and len(raw) == size * 4
                and begin >= previous and (not end or end > begin))
        frames.append(dict(op=op, begin=begin, end=end, words=list(struct.unpack(f'<{size}I', raw))))
        previous = max(end, begin)
    result = dict(summary=h, frames=frames, complete=False, powered_block_observed=False,
                  fresh_engine_mask=0, fresh_l3=False, hardware_ownership=False)
    pipe_prefix = 'intel-park-pipe:'
    pipe_rows = [line for line in lines if line.startswith(pipe_prefix)]
    if pipe_rows:
        require((rc1e_trial or upper_trial) and len(pipe_rows) == len(frames) and backing_guard.get('pages') == 1484)
        endpoints = []
        for i, (line, frame) in enumerate(zip(pipe_rows, frames)):
            pipe = fields(line, pipe_prefix, ('v', 'n', 'samples', 'physical', 'frame0', 'frame1'),
                          ('physical', 'frame0', 'frame1'))
            count, first, last = (pipe[k] for k in ('samples', 'frame0', 'frame1'))
            require(pipe['n'] == i and pipe['physical'] == backing_guard['physical'] and
                    0 <= count <= 2 and max(first, last) < 0xffffffff and
                    (count or not first) and (count == 2 or not last) and
                    (not frame['end'] or (count == 2 and (last - first) & 0xffffffff <= 8)))
            endpoints.append(pipe)
        result['pinned_pipe'] = dict(v=1, samples=endpoints,
                                     all_packets_bracketed=all(f['end'] for f in frames))
    require(not upper_trial or not frames or pipe_rows)
    if not detailed:
        require(not any(l.startswith(('intel-park-rc6-clock: ', 'intel-park-rewake: ')) for l in lines))
    if not rc1e_trial:
        require(not any(line.startswith('intel-park-rc1e:') for line in lines))
    if cold_trial:
        result['cold'] = cold_park_result(lines, h['poll_origin_us'], timed, detailed, drain_edge)
    elif rc1e_trial:
        wake_prefix = 'intel-park-forcewake:'
        wakes = [line for line in lines if line.startswith(wake_prefix)]
        rc1e_rows = [line for line in lines if line.startswith('intel-park-rc1e:')]
        require(len(wakes) == len(rc1e_rows) == 1 and
                not any(line.startswith('intel-park-rc6:') for line in lines))
        wake_keys = ('attempted', 'writes', 'rewake_us', 'write_enter_us', 'store_us',
                     'write_exit_us', 'ack_clear_us', 'guard_exit_us', 'stop_us')
        wake = fields(wakes[0], wake_prefix, ('v', *wake_keys), versions=(2,))
        require(not any(wake[k] for k in wake_keys))
        row = fields(rc1e_rows[0], 'intel-park-rc1e:', ('v', 'reads', 'cpd_before', 'cpd_after'),
                     ('cpd_before', 'cpd_after'))
        reads, before, after = (row[k] for k in ('reads', 'cpd_before', 'cpd_after'))
        require(0 <= reads <= 2 and max(before, after) <= 0xffffffff and
                (reads or not before) and (reads == 2 or not after) and
                (not h['attempts'] or reads >= 1) and (reads != 2 or h['reopened']))
        result['rc1e'] = row
    else:
        require(not any(l.startswith(('intel-park-rc6:', 'intel-park-forcewake:')) for l in lines))
    guards = [line for line in lines if line.startswith('intel-park-guard: ')]
    require(len(guards) == int(scoped))
    if scoped:
        result['cold']['guard'] = park_guard_result(guards[0], h['poll_origin_us'], result['cold'])
    vcs1_rows = [line for line in lines if line.startswith('intel-park-vcs1: ')]
    require(len(vcs1_rows) == int(vcs1_trial))
    if vcs1_trial:
        result['vcs1'] = park_vcs1_result(vcs1_rows[0], h, frames, flush.get('idle_policy'))
    if upper_trial:
        result['upper'] = upper_result(lines, result['cold'], h, backing_guard)
    else:
        require(not any(line.startswith(('intel-park-upper: ', 'intel-park-upper-sample: ')) for line in lines))
    if dma_trial:
        result['dma'] = park_dma_result(lines, h, result['cold'], result['upper'])
    else:
        require(not any(line.startswith('intel-park-dma: ') for line in lines))
    edges = [line for line in lines if line.startswith('intel-park-edge: ')]
    require(len(edges) == int(edge_trial))
    if edge_trial:
        result['edge'] = park_edge_result(edges[0], h['poll_origin_us'], result['cold'])
        if drain_edge and result['edge']['begin']:
            samples = result['cold']['samples']
            require(len(samples) == 2 and result['dma']['summary']['complete'] and
                    result['dma']['summary']['end'] <= samples[1]['begin'] < result['edge']['begin'])
    if pre_reset:
        baseline = flush.get('samples', [])
        stop = flush.get('stop_messages')
        if frames:
            require(baseline and baseline[0]['end'] <= frames[0]['begin'])
        if h['returned_us']:
            require(h['returned'] and h['attempts'] == h['returns'] and h['opened'] == h['unmapped']
                    and previous <= h['returned_us'])
        if h['prepare_us']:
            require(0 < h['returned_us'] <= h['prepare_us'])
        if stop:
            require(0 < h['prepare_us'] <= stop['begin'])
        interval_complete = bool(h['prepare_us'])
    else:
        interval_complete = len(cold.get('samples', [])) == 9
    if not (h['sampled'] and h['returned'] and h['reopened'] and interval_complete):
        require(not wake_complete)
        return result
    target = RC1E if rc1e_trial else PARK
    require(h['attempts'] == h['returns'] == 2 and h['opened'] == h['unmapped'] == 1 and
            tuple(h[k] for k in regs) == (AUTO, PARK, PARK, target, PARK, target, AUTO, PARK))
    if rc1e_trial:
        require(reads == 2 and before == after and before != 0xffffffff)
    if vcs1_trial:
        require(result['vcs1']['restore'] and result['vcs1']['set'] == result['vcs1']['at_return'] == 10)
    if edge_trial:
        require(result['edge']['complete'])
    polls = [f for f in frames if f['op'] == 1]
    first_poll = 6 if cold_trial else 0
    poll_count = 8 - first_poll
    require(1 <= len(polls) <= poll_count and h['held'] in (0, 2) and (h['held'] or len(polls) == poll_count))
    require([f['op'] for f in frames] == [0] + [1]*len(polls) + [2]*h['held'] + [3])
    if spaced:
        origin = h['poll_origin_us']
        require(frames[0]['end'] <= origin and frames[-2]['end'] <= origin + 10000)
        require(all((f['begin'] - origin) // 1250 == i for i, f in enumerate(polls, first_poll)))
    if cold_trial:
        require(len(result['cold']['samples']) == 2 and
                0 < result['cold']['wake']['rewake_us'] <= polls[0]['begin'])
    for f in frames:
        w = f['words']
        expected = (15, 16, 20, 15)[f['op']]
        if ordered_l3 and f['op'] == 1:
            require(len(w) >= 3)
            expected = 15 if (w[0] | w[1]) & GAM else 25
        require(len(w) == expected and 0xffffffff not in w
                and 0 < f['end'] - f['begin'] <= 10000)
    require(open_frame(frames[0]['words'], strict_reset) and open_frame(frames[-1]['words'], strict_reset)
            and frames[-2]['end'] - polls[0]['begin'] <= 10000)
    if pre_reset:
        points = cold.get('samples', [])
        panel_samples = len(frames) + (2 if cold_trial else 0)
        require(points and h['panel_checks'] == 2 * panel_samples and h['plane'] & (1 << 31)
                and h['plane'] == points[0]['plane'] and h['surface'] & ~8 == points[0]['programmed'] & ~8
                and h['live'] == points[0]['live'] == h['surface'] & ~8)
        require(baseline[0]['rc_control'] == AUTO and baseline[0]['rc_target'] == PARK
                and h['smi_checks'] == 4 and h['smi_last'] == flush['smi_guard']['first'])
    else:
        require(change['summary']['apply_end'] <= frames[0]['begin'] and frames[-2]['end'] <= timing['gt_end']
                and cold['samples'][5]['end'] <= frames[-1]['begin'] < frames[-1]['end'] <= change['summary']['restore_begin'])
    low = high = fresh = drained = False
    engine_ack = go_closed = request_closed = response_closed = 0
    reset_reasons = RESET_REASONS if strict_reset else 0x8000
    reset_acks = RESET_ACKS if strict_reset else 0x400
    for index, f in enumerate(polls):
        require(not drained)
        w = f['words']
        idle = True
        if ordered_l3:
            if len(w) == 25:
                idle = all(not value & 0xff0000 for value in w[3:7] + w[17:21]) and bool(w[7] & w[21] & 1)
                w = w[:3] + w[8:17] + [int(idle)] + w[22:]
            else:
                w = w[:12] + [0] + w[12:]
        previous_widi_closed = bool(go_closed & (1 << 5))
        pulse = bool(w[4] & 1)
        widi_bracket_closed = not (w[3] | w[5]) & 0x11
        require(not w[4] & 2 and (not (pulse or previous_widi_closed) or widi_bracket_closed))
        for start in (0, 13):
            req, resp, reset = w[start:start+3]
            require(not (req & (request_closed | reset_reasons) or resp & response_closed or
                         (req & ~resp & GAM) or reset & reset_acks))
            request_closed |= ~req & GAM
            response_closed |= ~resp & GAM
            if start == 0:
                require(not pulse or request_closed)
                for i, bit in enumerate((0, 1, 2, 4, 3, 6)):
                    v = w[6+i]
                    ack = (i < 5 and v & 0x20)
                    permit = v & 0x10
                    require(v & 0x11 != 1 and (request_closed & (1 << bit) or (permit and not ack))
                            and (not ack or (not permit and response_closed & (1 << bit)))
                            and (not engine_ack & (1 << i) or ack) and (not go_closed & (1 << i) or not permit))
                    if ack:
                        engine_ack |= 1 << i
                    if not permit:
                        go_closed |= 1 << i
        closed = arbiter(w[:3], False, strict_reset) and arbiter(w[-3:], False, strict_reset)
        if (closed and widi_bracket_closed and not w[11] & 0x11 and
                (not ordered_l3 or (idle and engine_ack == 31 and go_closed == 63))):
            if not pulse:
                low = True
            elif low and not high:
                fresh = True
                if ordered_l3:
                    result['post_engine_l3_poll'] = index
        elif ordered_l3:
            require(not fresh)
            low = False
        high = pulse
        drained = bool(closed and fresh and engine_ack == 31 and go_closed == 63 and w[12] & 1)
    require(drained == bool(h['held']) and all(held_frame(f['words'], strict_reset) for f in frames if f['op'] == 2))
    if rc1e_trial and drained:
        require(frames[-2]['begin'] - frames[-3]['end'] >= 250)
    result.update(complete=True, powered_block_observed=drained, fresh_engine_mask=engine_ack, fresh_l3=fresh)
    if 'pinned_pipe' in result:
        result['pinned_pipe']['drain_observed_with_original_pin'] = drained
    return result
