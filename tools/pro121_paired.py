"""Join repeat copies, independent workspace reads and CPU0 observations."""
from pro121_callers import rows
from pro121_order import replay as order_replay
from pro121_repeat import match_frames
from pro121_scanline import VTOTAL


def table(text, name, fields):
    records = list(rows(text, 'pro121-'+name+':', fields))
    if any(max(r) >= 2**64 for r in records):
        raise ValueError('out of range '+name)
    return records


def collision(upload):
    if not upload['nominal_consistent']:
        return None
    _, y, _, height = upload['rect']
    top, bottom = y//8*8, (y+height+7)//8*8
    return any(top <= (upload['pre']['line']+i) % VTOTAL < bottom
               for i in range(upload['lines']+1))


def read_overlap(worker, frame, transfers):
    _, ready, run, entry, acquired, copied, returned, released, ok, scope = worker
    _, start, end, held, depth, owner, call, _, serial, *_ = frame
    if (not 0 < entry <= acquired <= copied < returned <= released or ok!=1 or not scope
            or (ready and not ready <= run <= entry)):
        raise ValueError('invalid worker lifecycle')
    own = [b for b in transfers if b[9]==entry]
    if any(not acquired <= b[1] < b[2] <= returned for b in own):
        raise ValueError('transfer outside open')
    same = owner==entry
    if same and (held or call!=33 or not depth or scope!=serial or
                 not acquired <= start < end <= released):
        raise ValueError('inconsistent foreign ownership')
    if acquired < start < returned and not same:
        raise ValueError('lost worker owner')
    return dict(worker_owner=same, transfers=len(own),
                usb_overlap=same and any(b[1] < start < end < b[2] for b in own))


def replay(text, cost, uploads=None):
    service = None
    if cost.get('native_budget_changed'):
        from pro121_service import verify
        service = verify(text, cost)
    order = order_replay(text)
    report = cost['report']
    hz = report['tick']['tsc']['mhz']
    refs = table(text,'ref',4)
    _, left, origin, right = refs[0]
    def pm(t):
        return origin+(t-(left+right)/2)/hz
    frames = table(text,'frame',13)
    ticks = table(text,'frame-ticks',5)
    workers = table(text,'worker',10)
    attempts = table(text,'attempt',5)
    if (table(text,'combined',4)!=[[1,len(frames),12,0]] or not 16<=len(frames)<=80
            or len(workers)!=12 or len(attempts)!=12 or len(ticks)!=len(frames)
            or (uploads is not None and len(uploads)!=len(frames))):
        raise ValueError('incomplete combined capture')
    (version, initial, resumed, spawn, created, verified, retired), = table(text,'paired',7)
    if (version, verified, retired)!=(1,12,1) or not origin<=initial<=resumed<=spawn<=created:
        raise ValueError('unverified worker or pre-blit yield')
    coverage = []
    prev = right
    for i, (frame, tick) in enumerate(zip(frames,ticks)):
        n, start, end, held, depth, owner, call, points, serial, halt, wake, switches, irqs = frame
        index, before, inside, after, peak = tick
        if (n!=i or index!=i or not prev<start<end<refs[-1][1] or held>1 or
                (held and (not depth or owner or call or not points)) or (not held and points) or
                before>=start or (after and after<=end) or (before and after and not 0<peak<=after-before)
                or (i and any(x<y for x,y in zip(frame[8:],frames[i-1][8:])))):
            raise ValueError('inconsistent frame or tick window')
        prev=end
        result=dict(index=i,elapsed_us=(end-start)/hz,held=bool(held),points=points,owner_syscall=call,
                    tick_entries=inside,peak_tick_gap_us=peak/hz if before and after else None,
                    next_tick_us=(after-end)/hz if after else None)
        if i:
            result['since_previous_start'] = dict(zip(
                ('io_scopes','halts','idle_returns','switches','other_interrupts'),
                (x-y for x,y in zip(frame[8:],frames[i-1][8:]))))
        if uploads is not None:
            u=uploads[i]
            _,_,width,height=u['rect']
            expected=-(-height//(65536//(4*width)))
            low=origin+(start-right)/report['tick']['tsc']['high_mhz']
            high=origin+1+(end-left)/report['tick']['tsc']['low_mhz']
            if u['pre']['begin']+1<low or u['post']['end']>high:
                raise ValueError('frame outside calibrated bounds')
            if u['index']!=i or points!=(expected if held else 0):
                raise ValueError('incomplete per-upload checkpoint coverage')
            result.update(expected=expected, intersects_scanout=collision(u))
        coverage.append(result)
    if sum(f[7] for f in frames)!=cost['graphics']['framebuffer']['points']:
        raise ValueError('checkpoint total mismatch')
    copies = match_frames(text,cost,uploads)['copies']
    bulks = table(text,'bulk',10)
    trials = []
    prior = copies[3]['end']
    if not prior<=spawn<=created<=copies[4]['begin']:
        raise ValueError('worker outside paired phase')
    for i,(attempt,worker) in enumerate(zip(attempts,workers)):
        n, turns, issue, sent, reply = attempt
        c=copies[i+4]
        if (n!=i+4 or worker[0]!=i or turns!=i%4 or
                not prior<=issue<=sent<=c['begin']<c['end']<=reply):
            raise ValueError('invalid paired request order')
        prior=reply
        if uploads is None:
            ids=[j for j,f in enumerate(frames) if c['begin'] <= pm((f[1]+f[2])//2) <= c['end']]
            if len(ids)!=1:
                raise ValueError('ambiguous VM copy')
            idx=ids[0]
        else:
            idx=c['upload']
        frame=frames[idx]
        r=read_overlap(worker,frame,bulks)
        _,ready,run,entry,acquired,copied,returned,released,_,_=worker
        if not issue<=pm((entry+released)//2)<=reply:
            raise ValueError('unmatched workspace read')
        r['bulk_coverage']=not order['transfer_limit'] or released<=bulks[-1][2]
        r.update(index=n,frame=idx,yields=turns,pre_blit_us=c['begin']-sent,
                 ready_to_dispatch_us=(run-ready)/hz if ready else None,
                 request_to_gate_us=(acquired-entry)/hz,owned_us=(released-acquired)/hz,
                 entry_relative_to_copy_us=(entry-frame[1])/hz,
                 release_relative_to_copy_end_us=(released-frame[2])/hz)
        trials.append(r)
    return dict(attempts=len(trials),usb_overlap=sum(r['usb_overlap'] for r in trials),
                worker_overlap=sum(r['worker_owner'] for r in trials),trials=trials,
                startup_yield_us=resumed-initial,worker_spawn_us=created-spawn,
                reads_with_usb=sum(bool(r['transfers']) for r in trials),
                coverage=coverage,pipe_checked=uploads is not None,
                budgets=[s for s in report['simulation'] if s['budget_us'] in (125,250,500,1000)],
                counters=report['totals'],policy_changed=service is not None,service=service)
