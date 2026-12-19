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
    if (version not in (1, 2) or bad or not started or started != finished or not tail
            or count != len(spans) or count > 128):
        raise ValueError('incomplete USB gap capture')
    summary = table(text, 'usb-flags', 2)
    flags = table(text, 'usb-if', 5)
    irq = table(text, 'usb-irq', 3)
    if version == 1 and (summary or flags or irq):
        raise ValueError('mixed USB versions')
    if version == 2 and (len(summary) != 1 or max(summary[0]) > started or len(flags) != count):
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
        if version == 2:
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
    if version == 2 and (irq_pos != len(irq) or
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
            if version == 2:
                bits = results[s[0]]['if_bits']
                item.update(poll_if=bits['poll'], leave_if=bits['leave'],
                            irq0_saved_if=bits['irq0_saved'][index-s[16]], resume_if=bits['resume'])
        gaps.append(item)
    result = dict(transfers=started, yields=pos, waits=count-pos, max_tail_us=tail/mhz,
                spans=results, longest=gaps)
    if version == 2:
        result['if_enabled'] = dict(start=summary[0][0], finish=summary[0][1],
                                    irq0_samples=len(irq), irq0_set=sum(v[2]-1 for v in irq))
    return result
