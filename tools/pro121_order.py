"""Correlate resolved opens and synchronous xHCI transfers with the first blit."""
from pro121_callers import rows
from pro121_startup import replay as startup_replay, ROLES
from pro121_tick import decode

STATES = ('before_claim', 'ready', 'running', 'other')


def replay(text):
    gate = startup_replay(text)
    anchors = list(rows(text, 'pro121-ref:', 4))
    return analyze(text, gate, anchors, decode(text)['tsc'])


def analyze(text, gate, anchors, rate):
    head = list(rows(text, 'pro121-order:', 6))
    ready = list(rows(text, 'pro121-ready:', 1))
    request = list(rows(text, 'pro121-request:', 5))
    paths = list(rows(text, 'pro121-path:', 7))
    transfers = list(rows(text, 'pro121-bulk:', 10))
    if len(head)!=1 or len(ready)!=1 or len(request)!=1:
        raise ValueError('missing or duplicate desktop order report')
    version, claim, count, total, found, invalid = head[0]
    limit = {1:48, 2:96}.get(version, 0)
    if (not limit or invalid or found>1 or count>12 or total>limit or
            len(paths)!=count+found or len(transfers)!=total):
        raise ValueError('incomplete order capture')
    _, left, origin, right = anchors[0]
    stop = anchors[-1][1]
    blit = gate['edges'][0]['tsc']
    end = next(e['tsc'] for e in gate['edges'] if e['event']=='return')
    mhz = rate['mhz']
    def offset(t):
        return (t-blit)/mhz
    def bounds(t):
        return (origin+(t-right)/rate['high_mhz'], origin+1+(t-left)/rate['low_mhz'])
    loop = ready[0][0]
    if not right < claim < blit < end < stop or not bounds(claim)[0] < loop+1 or loop > bounds(blit)[1]:
        raise ValueError('desktop readiness outside startup')
    literal = None
    asked, copied, returned, caller, success = request[0]
    if any(request[0]):
        if not right < asked < copied < returned < stop or caller not in (1,2,3) or success>1:
            raise ValueError('invalid workspace request')
        literal = dict(entry_tsc=asked, entry_us=offset(asked), copied_us=offset(copied),
                       return_us=offset(returned), actor=ROLES[caller], success=bool(success))
    previous = right
    opens = []
    for i, (index, entry, resolved, actor, syscall, workspace, depth) in enumerate(paths):
        if (index!=(12 if i==count else i) or not right < entry < resolved < stop or
                actor not in (1,2,3) or workspace>1 or syscall not in (3,33) or
                (i<count and resolved<=previous) or max(paths[i])>=2**64):
            raise ValueError('invalid resolved open')
        previous = resolved
        opens.append(dict(entry_tsc=entry, entry_us=offset(entry), resolved_us=offset(resolved),
                          actor=ROLES[actor], syscall=syscall, workspace=bool(workspace), depth=depth))
    workspace = opens.pop() if found else None
    first = next((o for o in opens if o['workspace']), None)
    if ((first and first!=workspace) or (workspace and not workspace['workspace']) or
            (workspace and not first and (count!=12 or paths[-1][2]<=paths[-2][2]))):
        raise ValueError('inconsistent first workspace open')
    previous = right
    bulk = []
    for i, (index, start, done, actor, syscall, depth, incoming, size, state, entry) in enumerate(transfers):
        if (index!=i or not previous < start < done < stop or actor not in (1,2,3) or
                state>3 or bool(state)!=(start>=claim) or not 0<size<=4096 or incoming>1 or
                (entry and not right<entry<start) or (syscall in (3,33))!=bool(entry) or
                max(transfers[i])>=2**64):
            raise ValueError('invalid or unfinished bulk transfer')
        previous=start
        bulk.append(dict(start_us=offset(start), end_us=offset(done), actor=ROLES[actor],
                         syscall=syscall, depth=depth, incoming=bool(incoming), bytes=size,
                         desktop=STATES[state], open_entry_tsc=entry,
                         literal_request=bool(literal and entry==asked),
                         first_workspace=bool(workspace and entry==workspace['entry_tsc']),
                         spans_entry=start<blit<done, spans_copy=start<blit and end<done))
    low, high = bounds(blit)
    return dict(claim_us=offset(claim), loop_us_range=[loop-high,loop+1-low],
                literal_request=literal, first_workspace=workspace, opens=opens, transfers=bulk,
                first_open_limit=count==12, transfer_limit=total==limit,
                covering_copy=[i for i,t in enumerate(bulk) if t['spans_copy']])
