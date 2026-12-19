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
    if (version != 1 or bad or not started or started != finished or not tail
            or count != len(spans) or count > 128):
        raise ValueError('incomplete USB gap capture')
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
        prev = row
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
        gaps.append(item)
    return dict(transfers=started, yields=pos, waits=count-pos, max_tail_us=tail/mhz,
                spans=results, longest=gaps)
