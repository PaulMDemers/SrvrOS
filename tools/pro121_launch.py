"""Independently replay launch decisions and match every saved write to its rectangle."""
from pro121_burst_trace import consistent,stats
from pro121_pass import records,stamp

DESKTOP='pro121-launch-desktop: wait_us=10000 retries=8'
DIAGONAL=DESKTOP+' diagonal=1 rows=832 pixels=960000 order_us=1650'
LARGE=DIAGONAL+' large_rows=912 large_pixels=1150000 large_us=1800'
EXTREME=DESKTOP+' tiers=3 extreme_rows=1040 extreme_pixels=1600000 extreme_us=2400'
SHARED=EXTREME+' shared=1'
FOURTH=DESKTOP+' tiers=4 fourth_rows=1056 fourth_pixels=1850000 fourth_us=3000 shared=1'


def copy_budget(w,h,diagonal,large=False,extreme=False,fourth=False):
    if not diagonal:
        return 1545 if h<=800 and w*h<=921600 else 0
    if h<=832 and w*h<=960000:
        return 1650
    if large and h<=912 and w*h<=1150000:
        return 1800
    if extreme and large and h<=1040 and w*h<=1600000:
        return 2400
    return 3000 if fourth and extreme and large and h<=1056 and w*h<=1850000 else 0


def expected(y,w,h,probe,attempt,elapsed,control,diagonal=False,large=False,extreme=False,
             *,fourth=False,left=0,spent=0,requested=0):
    if control:
        hint=6000 if left>1 or spent else 100
        return (4,0) if attempt or (left and spent+elapsed+hint>10000) else (5,hint)
    budget=copy_budget(w,h,diagonal,large,extreme,fourth)
    if not budget:
        return 3,0
    a,b,line,f,g=probe
    if f!=g or b-a>5:
        delay=20
    else:
        # Test unwrapped intervals. Count the launch line conservatively
        # and include an eight-line guard at both vertical boundaries.
        reserve=1+((budget+20)*537000+5440*998-1)//(5440*998)
        if line>=y+h+8:
            line-=1646
        if line+reserve<=y-8:
            return 0,0
        delay=((y+h+8-line+1)*5440*1002+536999)//537000
    return (2,0) if attempt>=8 or spent+max(requested,elapsed)+delay>10000 else (1,delay)


def check(text,writes,frames,vm):
    fourth=FOURTH in text.splitlines()
    shared=fourth or SHARED in text.splitlines()
    extreme=shared or EXTREME in text.splitlines()
    if shared!=('pro121-shared-wait:' in text):
        raise ValueError('desktop and kernel wait scope mismatch')
    large=extreme or LARGE in text.splitlines()
    diagonal=large or DIAGONAL in text.splitlines()
    tiers=records(text,'pro121-launch-tiers:',6)
    third=records(text,'pro121-launch-three:',9)
    fourth_tiers=records(text,'pro121-launch-four:',12)
    base=[832,960000,1650,912,1150000,1800]
    if (tiers!=([base] if large and not extreme else []) or
            third!=([base+[1040,1600000,2400]] if extreme and not fourth else []) or
            fourth_tiers!=([base+[1040,1600000,2400,1056,1850000,3000]] if fourth else [])):
        raise ValueError('kernel and desktop launch tiers disagree')
    if text.count('pro121-launch-desktop:')!=1 or not (diagonal or DESKTOP in text.splitlines()):
        raise ValueError('missing desktop launch marker')
    [meta]=records(text,'pro121-launch-end:',2)
    raw=records(text,'pro121-launch:',15 if shared else 14)
    if meta!=[len(raw),0] or not 1<=len(raw)<=1536:
        raise ValueError('incomplete launch history')
    cursor=retry=left=spent=requested=0
    out=[]
    last=0
    for n,row in enumerate(raw):
        seq,first,x,y,w,h,attempt,action,delay=row[:9]
        sample=stamp(row[9:14],vm)
        if shared:
            if not left:
                left=row[14]
                spent=0
            if not 1<=left<=16 or row[14]!=left:
                raise ValueError('update restarted during launch')
        if (seq!=n or first!=cursor or first>=len(writes) or retry!=attempt or attempt>8 or
                not w or not h or x+w>2560 or y+h>1600 or not last<=sample[0]<=sample[1]<=writes[first][7]):
            raise ValueError('invalid launch order, clock or bounds')
        if not attempt:
            initial=sample
            requested=0
            rect=row[2:6]
        elif rect!=row[2:6]:
            raise ValueError('changed damage during retry')
        last=sample[1]
        if (action,delay)!=expected(y,w,h,sample,attempt,sample[1]-initial[0],vm,diagonal,large,extreme,
                                    fourth=fourth,left=left,spent=spent,requested=requested):
            raise ValueError('incorrect launch decision')
        if delay:
            if shared:requested+=delay
            retry+=1
            continue
        retry=0
        step=16384//w
        for j in range(0,h,step):
            if cursor>=len(writes) or writes[cursor][2:7]!=[3,x,y+j,w,min(step,h-j)]:
                raise ValueError('write outside approved rectangle')
            cursor+=1
        last=writes[cursor-1][13]
        pre=writes[first][7:12]
        post=writes[cursor-1][12:17]
        # Record timing misses independently of whether admission was legal.
        status=('admitted','wait','limit','size','control')[action]
        if action==0:
            if (pre[1]-sample[0]>20 or pre[3]!=pre[4] or
                    not consistent(sample[2],pre[2],pre[0]-sample[1]-1,pre[1]-sample[0]+1)):
                status='stale'
            elif post[1]-sample[0]+1>copy_budget(w,h,diagonal,large,extreme,fourth):
                status='overrun'
        out.append(dict(first=first,chunks=cursor-first,attempts=attempt+1,
                        initial_line=initial[2],line=sample[2],initial_us=initial[0],sample_us=sample[0],
                        delay_us=sample[0]-initial[0],to_write_us=pre[0]-sample[0],status=status))
        if fourth:
            out[-1]['budget_us']=copy_budget(w,h,diagonal,large,extreme,fourth)
        if extreme:
            out[-1]['probe_us']=sample[1]-sample[0]
        if shared:
            out[-1].update(left=left,requested_us=requested)
            spent+=max(requested,sample[0]-initial[0])
            left-=1
    if left or retry or cursor!=len(writes):
        raise ValueError('partial or unapproved writes')
    by_start={r['first']:r for r in out}
    matched=set()
    for frame in frames:
        i=frame['first_chunk']
        end=i+frame['chunks']
        selected=[]
        while i<end:
            r=by_start.get(i)
            if not r or i in matched or r['initial_us']<frame['begin_us']:
                raise ValueError('move does not own its launch')
            matched.add(i)
            selected.append(r)
            i+=r['chunks']
        if i!=end:
            raise ValueError('partial launch')
        if shared and [r['left'] for r in selected]!=list(range(len(selected),0,-1)):
            raise ValueError('split desktop update')
        tail=selected[-1]
        ordered=frame['ordered_us']-tail['sample_us']+1
        w,h=writes[tail['first']][5],sum(row[6] for row in writes[tail['first']:end])
        if tail['status']=='admitted' and ordered>copy_budget(w,h,diagonal,large,extreme,fourth):
            tail['status']='overrun'
        if fourth:
            frame['budgets_us']=[r['budget_us'] for r in selected]
        if diagonal:
            frame.update(after_write_us=frame['ordered_us']-writes[end-1][13],
                         status=[r['status'] for r in selected])
        frame.update(delay_us=sum(r['delay_us'] for r in selected),last_launch_to_order_us=ordered,
                     attempts=sum(r['attempts'] for r in selected),
                     admitted=all(r['status']=='admitted' for r in selected))
    def group(subset):
        return dict(moves=len(subset),delayed=sum(r['attempts']>1 for r in subset),
                    admitted=sum(r['admitted'] for r in subset),
                    delays_us=stats([r['delay_us'] for r in subset if r['attempts']>1]),
                    total_us=stats([r['ordered_us']-r['begin_us']+1 for r in subset]))
    return dict(rectangles=len(out),attempts=len(raw),exercised=sum(r['status']=='control' for r in out),
                admitted=sum(r['status']=='admitted' for r in out),
                exceptions=[r for r in out if r['status'] not in ('control','admitted')],
                automatic=group(frames[:96]),manual=group(frames[96:]),rows=out)
