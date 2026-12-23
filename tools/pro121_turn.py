"""Attribute physical upload decisions to Help capture batches, offline only."""
from collections import Counter
import re
from pro121_pass import records
from pro121_launch import LARGE, EXTREME, SHARED, FOURTH, copy_budget, expected as decision
from pro121_sustain import guard_records

PRESS, MOVE, RELEASE, CANCEL = 1, 2, 4, 8
TAGS = ('pro121-turn:', 'pro121-turn-end:', 'pro121-rect:', 'pro121-rect-end:')


def size_reason(w, h, large=False, extreme=False, fourth=False):
    pixels, rows = (1150000,912) if large else (960000,832)
    if extreme:
        pixels, rows = 1600000,1040
    if fourth:
        pixels, rows = 1850000,1056
    return ('fits', 'area', 'height', 'both')[(w*h > pixels) + 2*(h > rows)]


def bounds(x, y, nx, ny):
    # Include the 6x8 logical shadow. Clip at the panel before scaling.
    left, top = max(0, min(x, nx)), min(y, ny)
    right, bottom = min(1280, max(x, nx)+512), min(800, max(y, ny)+384)
    return (2*left, 2*top, 2*(right-left), 2*(bottom-top))


def rectangles(text, scan, writes, vm):
    fourth = FOURTH in text.splitlines()
    shared = fourth or SHARED in text.splitlines()
    extreme = shared or EXTREME in text.splitlines()
    large = extreme or LARGE in text.splitlines()
    [(count, dropped)] = records(text, 'pro121-rect-end:', 2)
    rows = records(text, 'pro121-rect:', 16 if shared else 14 if extreme else 12)
    updates = left = spent = 0
    if shared:
        [(cap,declared,unfinished)] = records(text,'pro121-shared-wait:',3)
        if cap!=10000 or unfinished:
            raise ValueError('invalid update boundary')
    if dropped or not 0 < len(rows) == count <= 1536:
        raise ValueError('incomplete physical rectangle log')
    [(opened,closed,*_)] = guard_records(text)
    [meta] = records(text, 'pro121-pass:', 10)
    begin, end = meta[2:4]
    cursor, previous = 0, opened
    hits, uncertain = set(scan['intersections']), set(scan['uncertain'])
    out = []
    for phase, lo, hi in [('startup', opened, begin), ('sample', begin, end), ('sustained', end, closed)]:
        expected = scan['guard']['phases'][phase]
        sums = Counter()
        if extreme:
            sums['max_wait_us'] = 0
        if large:
            sums['overrun'] = 0
        for j in range(expected['rectangles']):
            if cursor >= count:
                raise ValueError('short physical history')
            i, first, x, y, w, h, action, retries, line, elapsed, hit, unknown, *timing = rows[cursor]
            if (i != cursor or not max(lo,previous) <= first <= hi or not 1 <= elapsed <= hi-first+1 or
                    not w or not h or x+w > 2560 or y+h > 1600 or line >= 1646 or retries > 8):
                raise ValueError('invalid physical history')
            if extreme:
                wait,probe = timing[:2]
                if shared:
                    remaining,requested = timing[2:]
                    if not left:
                        updates += 1
                        left,spent = remaining,0
                    if (not 1<=left<=16 or left!=remaining or bool(retries)!=bool(requested)
                            or (requested and spent+requested>cap)):
                        raise ValueError('inconsistent shared allowance')
                    if vm:
                        hint = 6000 if left>1 or spent else 100
                        if requested!=(hint if spent+hint<=cap else 0) or retries!=int(bool(requested)):
                            raise ValueError('wrong VM shared retry')
                if ((not retries and wait) or probe>=elapsed or first+wait+elapsed-1>hi or
                        (action==0 and probe>5)):
                    raise ValueError('inconsistent retry timing')
                sums['max_wait_us'] = max(sums['max_wait_us'],wait+probe)
            reason = size_reason(w,h,large,extreme,fourth)
            if vm:
                if action != 4 or line or (not shared and retries != 1) or hit or unknown:
                    raise ValueError('invalid VM rectangle')
            elif action not in (0,2,3) or (action == 3) != (reason != 'fits') or (action == 3 and retries):
                raise ValueError('wrong size disposition')
            if large and action == 0:
                # Final line alone can disprove admission even outside the
                # detailed probe log. It cannot certify probe coherence.
                if decision(y,w,h,[0,0,line,0,0],retries,0,False,True,True,extreme,fourth=fourth) != (0,0):
                    raise ValueError('unsafe final scanline')
                sums['overrun'] += elapsed > copy_budget(w,h,True,True,extreme,fourth)
            step = 16384//w
            strips = (h+step-1)//step
            if hit+unknown > strips:
                raise ValueError('impossible overlap count')
            if phase == 'sample':
                raw = scan['launch']['rows'][j]
                if shared and (left,requested)!=(raw['left'],raw['requested_us']):
                    raise ValueError('shared allowance disagrees with sample')
                if extreme and (wait,probe)!=(raw['delay_us'],raw['probe_us']):
                    raise ValueError('retry timing disagrees with sampled launch')
                a = raw['first']
                ids = range(a,a+strips)
                if (writes[a][3:6] != [x,y,w] or writes[a+strips-1][4]+writes[a+strips-1][6] != y+h or
                        (first,line,retries,strips) != (raw['initial_us'],raw['line'],raw['attempts']-1,raw['chunks']) or
                        writes[a+strips-1][13]-raw['sample_us']+1 != elapsed or
                        hit != len(hits.intersection(ids)) or unknown != len(uncertain.intersection(ids))):
                    raise ValueError('rectangle disagrees with detailed strips')
                if large and action != {'control':4,'size':3,'limit':2}.get(raw['status'],0):
                    raise ValueError('launch action mismatch')
            sums.update(strips=strips,bytes=4*w*h,retries=retries,limits=action==2,
                        sizes=action==3,hits=hit,unknown=unknown,controls=action==4)
            sums['max_write_us'] = max(sums['max_write_us'],elapsed)
            out.append(dict(index=i,first_us=first,rect=[x,y,w,h],reason=reason,
                            action=action,line=line,retries=retries,write_us=elapsed,hits=hit,unknown=unknown))
            cursor += 1
            previous = first
            if extreme:
                previous = first+wait+elapsed-1
                out[-1].update(wait_us=wait,probe_us=probe,end_us=previous,
                               budget_us=copy_budget(w,h,True,True,True,fourth))
            if shared:
                out[-1].update(update=updates,left=left,requested_us=requested,spent_before_us=spent)
                spent += max(requested,wait)
                left -= 1
        if left:
            raise ValueError('update straddles phase boundary')
        if any(expected[k]!=v for k,v in sums.items()):
            raise ValueError('rectangle totals disagree')
    if shared and updates!=declared:
        raise ValueError('missing presentation')
    if cursor != count:
        raise ValueError('unaccounted rectangles')
    return out


def classify(text, scan, rects):
    fourth = FOURTH in text.splitlines()
    shared = fourth or SHARED in text.splitlines()
    extreme = shared or EXTREME in text.splitlines()
    [(count, dropped, uploaded)] = records(text, 'pro121-turn-end:', 3)
    lines = [s for s in text.splitlines() if s.startswith('pro121-turn:')]
    if dropped or uploaded != len(rects) or not count == len(lines) == text.count('pro121-turn:') <= 1536:
        raise ValueError('incomplete drag history')
    if extreme:
        [(_,closed,*_)] = guard_records(text)
    frames = scan['frames'][96:]
    prior_frame = scan['frames'][95]
    previous = prior_frame['ordered_us']
    phases = scan['guard']['phases']
    cutoff = phases['startup']['rectangles']+phases['sample']['rectangles']
    starts, releases, moved, later, prev_end = 0, 0, 0, 0, 0
    pressed = None
    axes = {}
    batches = []
    for index, line in enumerate(lines):
        columns = 14 if extreme else 12
        if not re.fullmatch(r'pro121-turn:(?: -?[0-9]{1,20}){%d}' % columns,line):
            raise ValueError('malformed drag batch')
        i,t,a,n,events,flags,x,y,nx,ny,w,h,*timing = map(int,line.split()[1:])
        if (i != index or t < previous or not prev_end <= a <= a+n <= len(rects) or n>16 or
                not 1 <= events <= 32 or not 1 <= flags <= 15 or (w,h)!=(506,376) or
                not -346 <= min(x,nx) <= max(x,nx) <= 1120 or not 44 <= min(y,ny) <= max(y,ny) <= 688 or
                (a and rects[a-1]['first_us']>t) or (n and rects[a]['first_us']<t)):
            raise ValueError('invalid drag ordering or geometry')
        previous, prev_end = t, a+n
        if flags & PRESS:
            pressed, starts, moved = t, starts+1, 0
            axes.clear()
        if pressed is None:
            raise ValueError('missing initial press')
        dx, dy = nx-x, ny-y
        kind, turns = 'edge', []
        # wide_step records a sampled movement only when the final position
        # changes. A poll can contain opposite deltas and still redraw Help.
        # Keep the whole upload and its checks, without consuming a frame.
        if fourth and flags & MOVE and a < cutoff and not (dx or dy):
            if (events<2 or not n or a+n>cutoff or not frames or
                    (x,y)!=(prior_frame['x'],prior_frame['y']) or
                    t<prior_frame['ordered_us'] or timing[1]>=frames[0]['begin_us']):
                raise ValueError('unverified same-position redraw')
            kind = 'redraw'
        elif flags & MOVE:
            if not n:
                raise ValueError('drag without upload')
            moved += 1
            if a < cutoff:
                if not frames:
                    raise ValueError('additional sampled move')
                prior_frame = f = frames.pop(0)
                if ((nx,ny,2*dx,2*dy,events)!=(f['x'],f['y'],f['dx'],f['dy'],f['events']) or
                        not f['begin_us'] <= rects[a]['first_us'] <= rects[a+n-1]['first_us'] <= f['ordered_us']):
                    raise ValueError('sampled movement mismatch')
            else:
                later += 1
            # Ignore one-pixel wobble. Compare observed displacements, not
            # raw device reports hidden by input queue coalescing.
            for axis,delta in [('x',dx),('y',dy)]:
                if abs(delta)<4:
                    continue
                if axis in axes:
                    last,when = axes[axis]
                    if last*delta<0 and t-when<=75000:
                        turns.append(axis)
                axes[axis] = delta,t
            kind = 'first' if moved==1 else 'reverse' if turns else 'early' if t-pressed<=100000 else 'steady'
        box = bounds(x,y,nx,ny)
        group = rects[a:a+n]
        if shared and n and (group[0]['left']!=n or group[0]['update']!=group[-1]['update']):
            raise ValueError('drag batch split across presentations')
        if flags & MOVE:
            for wx,wy in ((x,y),(nx,ny)):
                left,top,width,height = bounds(wx,wy,wx,wy)
                if not any(rx<=left and ry<=top and rx+rw>=left+width and ry+rh>=top+height
                           for rx,ry,rw,rh in (r['rect'] for r in group)):
                    raise ValueError('missing window extent')
        batches.append(dict(gesture=starts,age_us=t-pressed,kind=kind,axes=turns,dx=dx,dy=dy,
                            flags=flags,events=events,window=list(box),rectangles=group))
        if extreme:
            release,ordered = timing
            if (not t<=ordered<=closed or bool(release)!=bool(flags & RELEASE) or
                    (release and not t<=release<=ordered) or
                    (n and rects[a+n-1]['end_us']>ordered) or
                    (a and rects[a-1]['end_us']>t) or
                    (a+n<len(rects) and rects[a+n]['first_us']<ordered)):
                raise ValueError('invalid drag completion timing')
            previous = ordered
            batches[-1].update(poll_us=t,ordered_us=ordered,elapsed_us=ordered-t,
                               release_us=ordered-release if release else None,position=[nx,ny])
        if flags & (RELEASE|CANCEL):
            releases += bool(flags & RELEASE)
            pressed = None
    if frames or later != scan['guard']['moves']:
        raise ValueError('unmatched manual updates')
    return batches,starts,releases


def review(text, scan, writes, vm):
    fourth = FOURTH in text.splitlines()
    shared = fourth or SHARED in text.splitlines()
    extreme = shared or EXTREME in text.splitlines()
    large = extreme or LARGE in text.splitlines()
    rects = rectangles(text,scan,writes,vm)
    batches,starts,releases = classify(text,scan,rects)
    used = {r['index'] for b in batches for r in b['rectangles']}
    groups = {}
    kinds = ['edge','first','early','reverse','steady']
    if any(b['kind']=='redraw' for b in batches):
        kinds.append('redraw')
    for kind in kinds:
        part = [b for b in batches if b['kind']==kind]
        group = [r for b in part for r in b['rectangles']]
        groups[kind] = dict(batches=len(part),reasons=dict(Counter(r['reason'] for r in group)),
                            hits=sum(r['hits'] for r in group),
                            enlarged=sum(r['reason']!='fits' and size_reason(*b['window'][2:],large,extreme,fourth)=='fits'
                                         for b in part if b['flags'] & MOVE for r in b['rectangles']
                                         if len(b['rectangles'])==1))
    result = dict(starts=starts,releases=releases,groups=groups,batches=batches,
                outside=[r for r in rects if r['index'] not in used and (r['hits'] or r['reason']!='fits')])
    moves = [b for b in batches if b['flags'] & MOVE and b['kind']!='redraw']
    if large:
        expanded = [r for b in moves for r in b['rectangles']
                    if copy_budget(*r['rect'][2:],True,True)==1800]
        result['large_drag'] = dict(rectangles=len(expanded), retries=sum(r['retries'] for r in expanded),
                                    limits=sum(r['action']==2 for r in expanded),
                                    hits=sum(r['hits'] for r in expanded),
                                    unknown=sum(r['unknown'] for r in expanded),
                                    max_write_us=max((r['write_us'] for r in expanded),default=0))
    if extreme:
        late = moves[scan['manual']:]
        guard = scan['guard']
        if (sum(b['elapsed_us'] for b in late)!=guard['total_us'] or
                max((b['elapsed_us'] for b in late),default=0)!=guard['peak_us']):
            raise ValueError('sustained motion timing mismatch')
        result['release_us'] = [b['release_us'] for b in batches if b['flags'] & RELEASE]
        result['tiers'] = {}
        for budget in ((1650,1800,2400,3000,0) if fourth else (1650,1800,2400,0)):
            rows = [r for b in moves for r in b['rectangles'] if r['budget_us']==budget]
            result['tiers'][str(budget)] = dict(
                rectangles=len(rows),retries=sum(r['retries'] for r in rows),
                limits=sum(r['action']==2 for r in rows),hits=sum(r['hits'] for r in rows),
                unknown=sum(r['unknown'] for r in rows),
                overrun=sum(r['action']==0 and r['write_us']>budget for r in rows),
                max_write_us=max((r['write_us'] for r in rows),default=0),
                max_wait_us=max((r['wait_us']+r['probe_us'] for r in rows),default=0))
    if shared:
        updates = []
        for r in rects:
            if r['update']>len(updates):
                updates.append(dict(first=r['index'],count=r['left'],requested_us=0,wait_us=0,
                                    limits=0,hits=0))
            item = updates[-1]
            item['requested_us'] += r['requested_us']
            item['wait_us'] += r['wait_us']
            item['hits'] += r['hits']
            item['limits'] += r['action']==2
        result['shared'] = dict(updates=updates,multi=sum(u['count']>1 for u in updates),
                                late=sum(u['wait_us']>10000 for u in updates),
                                max_requested_us=max(u['requested_us'] for u in updates),
                                max_wait_us=max(u['wait_us'] for u in updates))
    return result
