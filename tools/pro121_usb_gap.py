"""Join the post-doorbell poll intervals to real scheduler yields and IRQ0 entries."""
import re
from pro121_paired import table
from pro121_tick_edges import NAMES


def replay(text, cost):
    headers = table(text, 'usb-gap', 6)
    spans = table(text, 'usb-span', 18)
    if len(headers) != 1:
        raise ValueError('missing or duplicate USB gap summary')
    version, started, finished, count, bad, tail = headers[0]
    if (version not in (1, 2, 3) or bad or not started or started != finished or not tail
            or count != len(spans) or count > 128):
        raise ValueError('incomplete USB gap capture')
    summary = table(text, 'usb-flags', 2)
    flags = table(text, 'usb-if', 5)
    irq = table(text, 'usb-irq', 3)
    if version == 1 and (summary or flags or irq):
        raise ValueError('mixed USB versions')
    if version >= 2 and (len(summary) != 1 or max(summary[0]) > started or len(flags) != count):
        raise ValueError('incomplete USB IF capture')
    irq_pos = starts = finishes = serviced = 0
    refs = table(text, 'ref', 4)
    report = cost['report']
    rate = report['tick']['tsc']
    mhz = rate['mhz']
    raw = table(text, 'yield', 8)
    calls = [(r[3], r[3]+r[4]) for r, s in zip(raw, cost['yields'], strict=True)
             if s['caller'] == 'storage_bulk_transfer']
    edges = table(text, 'edge', 16)
    transfers = table(text, 'bulk', 10)
    if len(transfers) != min(started, 96):
        raise ValueError('USB prefix length mismatch')
    loggers = [(name, int(a), int(b)) for name, a, b in re.findall(
        r'^workspace-cost: version=3 name=(\S+) start_us=(\d+) end_us=(\d+) ', text, re.M)]
    results, pos, prev = [], 0, None
    for i, row in enumerate(spans):
        (idx, seq, incoming, size, depth, call, start, now, spins, poll, leave,
         resume, done, observed, epochs, waited, before, after) = row
        if (i != idx or not 1 <= seq <= started or incoming > 1 or not 0 < size <= 4096
                or not depth or call > 256 or waited > 1 or spins % 256
                or not refs[0][3] < poll < leave < resume < done < refs[-1][1]
                or not 0 <= before <= after <= report['tick']['count']
                or not 1000 <= now-start < 2000000 or (observed and observed < start)):
            raise ValueError('invalid USB span')
        again = prev and prev[1] == seq
        if again:
            if (row[1:7] != prev[1:7] or row[12:14] != prev[12:14] or
                    poll != prev[11] or now-prev[7] < 1000 or spins <= prev[8]):
                raise ValueError('broken USB resume sequence')
        elif prev and (seq <= prev[1] or poll <= prev[12]):
            raise ValueError('overlapping USB commands')
        if seq <= len(transfers):
            b = transfers[seq-1]
            if b[4:8] != [call, depth, incoming, size] or not b[1] < poll < done < b[2]:
                raise ValueError('USB transfer disagrees with prefix')
        if not waited:
            if pos >= len(calls) or not leave < calls[pos][0] < calls[pos][1] < resume:
                raise ValueError('unmatched storage yield')
            pos += 1
        interval = (leave-poll)/mhz
        results.append(dict(transfer=seq, direction='in' if incoming else 'out', bytes=size,
            owner_call=NAMES.get(call,call), depth=depth, spins=spins-(prev[8] if again else 0),
            poll_us=interval, decision_gap_us=now-(prev[7] if again else start),
            service='wait' if waited else 'yield', service_us=(resume-leave)/mhz,
            remaining_us=(done-resume)/mhz, epochs=epochs, ticks=after-before,
            observed_after_check_us=observed-now if observed else None,
            logger=next((name for name,a,b in loggers if a <= start <= now <= b),None)))
        if version >= 2:
            ordinal, initial, leave_if, resumed, final = flags[i]
            if ordinal != i or max(flags[i][1:]) > 1:
                raise ValueError('invalid USB IF boundaries')
            if again:
                if initial != flags[i-1][3] or final != flags[i-1][4] or before < prev[17]:
                    raise ValueError('inconsistent USB IF continuation')
            else:
                if prev and before < prev[17]:
                    raise ValueError('overlapping USB tick ranges')
                starts += initial
                finishes += final
                serviced += 1
            saved = []
            for n in range(before, after):
                if irq_pos >= len(irq) or irq[irq_pos][:2] != [i, n] or irq[irq_pos][2] not in (1, 2):
                    raise ValueError('missing or invalid saved IRQ0 IF')
                saved.append(irq[irq_pos][2] - 1)
                irq_pos += 1
            results[-1]['if_bits'] = dict(poll=initial, leave=leave_if, resume=resumed,
                                          finish=final, irq0_saved=saved)
        prev = row
    if version >= 2 and (irq_pos != len(irq) or
            not starts <= summary[0][0] <= starts + started - serviced or
            not finishes <= summary[0][1] <= finishes + started - serviced):
        raise ValueError('inconsistent USB IF totals')
    if pos != len(calls):
        raise ValueError('missing storage yield')
    gaps = []
    for edge in edges:
        high, index, entry, gap = edge[:4]
        if not high:
            continue
        stop = entry-gap + 10000*mhz
        owners = [s for s in spans if s[10] < entry < s[11]]
        if len(owners) > 1:
            raise ValueError('ambiguous service interval')
        item = dict(index=index,gap_us=gap/mhz,span=None)
        if owners:
            s = owners[0]
            if not s[16] <= index < s[17]:
                raise ValueError('tick outside service')
            item.update(span=s[0], poll_covers_nominal=s[9] <= stop < s[10],
                        poll_to_tick_us=(entry-s[10])/mhz,
                        uninterrupted_epoch=s[14]==0)
            if version >= 2:
                bits = results[s[0]]['if_bits']
                item.update(poll_if=bits['poll'], leave_if=bits['leave'],
                            irq0_saved_if=bits['irq0_saved'][index-s[16]], resume_if=bits['resume'])
        gaps.append(item)
    result = dict(transfers=started, yields=pos, waits=count-pos, max_tail_us=tail/mhz,
                spans=results, longest=gaps)
    if version >= 2:
        result['if_enabled'] = dict(start=summary[0][0], finish=summary[0][1],
                                    irq0_samples=len(irq), irq0_set=sum(v[2]-1 for v in irq))
    chain = table(text, "usb-chain", 10)
    if version == 3:
        result["chain"] = decode_chain(chain, result, refs, transfers, spans, edges, report["tick"], tail)
    elif chain:
        raise ValueError("unexpected USB chain")
    return result


def decode_chain(rows, result, refs, prefix, spans, edges, tick, tail):
    """Reconstruct poll-start to software-finish intervals and intervening work."""
    if len(rows) != result['transfers'] or len(rows) > 512:
        raise ValueError('incomplete USB chain')
    mhz = tick['tsc']['mhz']
    by_id = {}
    for s in spans:
        by_id.setdefault(s[1], []).append(s)
    chain = []
    previous = ticks = epochs = starts = finishes = peak = 0
    for i, row in enumerate(rows, 1):
        seq, incoming, size, gap, duration, bits, gap_epochs, events, gap_ticks, ticks_in = row
        start = previous + gap
        end = start + duration
        ticks += gap_ticks
        epochs += gap_epochs + events
        if (seq != i or not gap or not duration or incoming > 1 or not 0 < size <= 4096
                or bits > 3 or not refs[0][3] < start < end < refs[-1][1]
                or ticks + ticks_in > tick['count'] or epochs >= 2**64
                or gap_ticks > gap_epochs or ticks_in > events):
            raise ValueError('invalid USB chain row')
        if i <= len(prefix):
            b = prefix[i-1]
            if b[0] != i-1 or b[6:8] != [incoming, size] or not b[1] < start < end < b[2]:
                raise ValueError('USB chain disagrees with startup')
        first, last = bits & 1, bits >> 1
        starts += first
        finishes += last
        services = by_id.get(i, [])
        if services:
            a, z = services[0], services[-1]
            flags = result['spans'][a[0]]['if_bits']
            if (a[2:4] != [incoming, size] or a[9] != start or z[12] != end
                    or flags['poll'] != first or flags['finish'] != last
                    or not ticks <= a[16] <= z[17] <= ticks + ticks_in
                    or sum(s[14]+s[17]-s[16] for s in services) > events):
                raise ValueError('USB chain disagrees with service')
        peak = max(peak, end - (services[-1][11] if services else start))
        between = None
        if chain:
            between = dict(us=gap/mhz, epochs=gap_epochs, ticks=gap_ticks,
                           from_if=chain[-1]['finish_if'], to_if=first)
        chain.append(dict(transfer=i, direction='in' if incoming else 'out', bytes=size,
                          start=start, end=end, elapsed_us=duration/mhz, services=len(services),
                          start_if=first, finish_if=last, epochs=events, ticks=ticks_in,
                          gap_before=between))
        ticks += ticks_in
        previous = end
    totals = result['if_enabled']
    if (starts, finishes, peak) != (totals['start'], totals['finish'], tail):
        raise ValueError('USB chain totals mismatch')
    # Nominal is relative to the previous entry, not hardware assertion time.
    for item, edge in zip(result['longest'], (e for e in edges if e[0]), strict=True):
        nominal = edge[2] - edge[3] + 10000*mhz
        item['nominal_location'] = None
        if chain[0]['start'] <= nominal < chain[-1]['end']:
            r = next(x for x in chain if nominal < x['end'])
            phase = 'gap_before' if nominal < r['start'] else 'transfer'
            item['nominal_location'] = dict(transfer=r['transfer'], phase=phase,
                                            relative_to_start_us=(nominal-r['start'])/mhz)
        if item['span'] is not None:
            seq = spans[item['span']][1]
            first = seq
            while first > 1 and not chain[first-2]['services']:
                first -= 1
            item['preceding_unserviced'] = seq-first
    return chain
