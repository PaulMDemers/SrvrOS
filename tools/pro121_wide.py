"""Compare ordinary desktop damage during automatic and pointer-driven moves."""
import re
from pro121_cycle import verify_exit
from pro121_pass import records,stamp,check_distance
from pro121_burst_trace import stats,consistent
from pro121_launch import DIAGONAL,LARGE,EXTREME,SHARED,FOURTH
from pro121_sustain import coverage,has_coverage


def overlap(first,last,top,bottom):
    a,b,lo,f,g=first
    c,d,hi,j,k=last
    if (f!=g or j!=k or max(b-a,d-c)>50 or d-a>=16000 or (j-f)%2**32>1 or
            not consistent(lo,hi,c-b-1,d-a+1)):
        return None
    return any(top<=(lo+q)%1646<bottom for q in range((hi-lo)%1646+1))


def measure(text,vm=False):
    verify_exit(text)
    fourth=FOURTH in text.splitlines()
    extreme=fourth or EXTREME in text.splitlines() or SHARED in text.splitlines()
    large=extreme or LARGE in text.splitlines()
    diagonal=large or DIAGONAL in text.splitlines()
    [meta]=records(text,'pro121-pass:',10)
    control,owner,begin,end,count,n,*errors=meta
    stops=records(text,'pro121-stop:',14)
    writes=records(text,'pro121-write:',17)
    moves=[s for s in text.splitlines() if s.startswith('pro121-wide:')]
    [summary]=[s for s in text.splitlines() if s.startswith('pro121-wide-end:')]
    match=re.fullmatch(r'pro121-wide-end: moves=96 manual=([0-9]{1,2}) closed=1',summary)
    if (not match or text.count('pro121-wide:')!=len(moves) or
            text.count('pro121-wide-manual: x=128 y=160 width=506')!=1 or
            text.count('pro121-wide-end:')!=1 or len(moves)!=96+int(match[1]) or len(moves)>112 or
            control!=int(vm) or not owner or not 0<begin<end or any(errors) or
            n!=16 or len(stops)!=16 or not 1<=count==len(writes)<=8192):
        raise ValueError('incomplete wide trial')
    last=begin
    uncertain,intersections=[],[]
    for idx,row in enumerate(writes):
        i,pid,kind,x,y,w,h=row[:7]
        a,b,lo,f,g=stamp(row[7:12],vm)
        c,d,hi,j,k=stamp(row[12:],vm)
        if (i!=idx or not 1<=kind<=5 or not w or not h or x+w>2560 or y+h>1600 or
                not last<=a<=b<=c<=d<=end):
            raise ValueError('invalid extent or clock')
        last=d
        if not vm:
            hit=overlap(row[7:12],row[12:],y,y+h)
            if hit is None:
                uncertain.append(i)
            elif hit:
                intersections.append(i)
    x,y,last,cursor=128,160,begin,0
    frames,other,holds=[],[],[]
    for i,line in enumerate(moves):
        if not re.fullmatch(r'pro121-wide:(?: -?[0-9]{1,12}){9}',line):
            raise ValueError('malformed frame')
        phase,index,oldx,oldy,nx,ny,a,b,events=map(int,line.split()[1:])
        auto=i<96
        if (phase!=(1 if auto else 2) or index!=(i+1 if auto else i-95) or (oldx,oldy)!=(x,y)
                or not last<=a<b<=end or not 0<=events<=32):
            raise ValueError('frame order or continuity')
        if auto:
            dx,dy=((64,0),(94,7),(80,18),(100,70) if large else (64,32))[i//24] if diagonal else (64,0)
            dx = dx if i//6%2==0 else -dx
            dy = dy if i%6<3 else -dy
            if extreme and i>=84:
                dx = 100 if i%2==0 else -100
            if extreme and i>=90:
                dx,dy = (303,106)
                if fourth and i>=92:
                    dx,dy = (371,131) if i<94 else (326,137)
                if i%2:
                    dx,dy = -dx,-dy
            if (nx!=x+dx or ny!=y+dy
                    or (index%6==0 and ny!=160)):
                raise ValueError('wrong automatic trajectory')
        elif not events or not -346<=nx<=1120 or not 44<=ny<=688 or (nx,ny)==(x,y):
            raise ValueError('missing real drag')
        while cursor<count and writes[cursor][13]<=a:
            other.append(cursor)
            cursor+=1
        first=cursor
        while cursor<count and writes[cursor][7]<b:
            cursor+=1
        batch=writes[first:cursor]
        if not batch or batch[0][7]<a or batch[-1][13]>b or any(w[1:3]!=[owner,3] for w in batch):
            raise ValueError('missing or foreign writes')
        if auto:
            # Verify the whole old/new union, including shadow and short final strip.
            width,height=1024+2*abs(nx-x),768+2*abs(ny-y)
            step=16384//width
            expected=[[2*min(nx,x),2*min(ny,y)+j,width,min(step,height-j)]
                      for j in range(0,height,step)]
            if [row[3:7] for row in batch]!=expected:
                raise ValueError('incorrect automatic damage')
        else:
            # The cursor may enlarge a clip. Require both visible window bounds.
            for wx,wy in ((x,y),(nx,ny)):
                left,right=max(0,wx*2),min(2560,(wx+512)*2)
                bottom=min(1600,(wy+384)*2)
                top=wy*2
                for start,stop in sorted((w[4],w[4]+w[6]) for w in batch if w[3]<=left and w[3]+w[5]>=right):
                    if start<=top:top=max(top,stop)
                if top<bottom:
                    raise ValueError('missing drag coverage')
        cross=None if vm else overlap(batch[0][7:12],batch[-1][12:],min(y,ny)*2,min(1600,(max(y,ny)+384)*2))
        frames.append(dict(move=i+1,manual=not auto,x=nx,y=ny,events=events,dx=2*(nx-x),dy=2*(ny-y),
                           begin_us=a,ordered_us=b,first_chunk=first,chunks=len(batch),
                           write_us=batch[-1][13]-batch[0][7]+1,band_overlap=cross))
        x,y,last=nx,ny,b
        if auto and index%6==0:
            row=stops[index//6-1]
            check_distance(row[4:9],row[9:],row[3],row[2],vm)
            if (row[:2]!=[index,cursor] or row[4]<b or row[10]>end or
                    (cursor<count and writes[cursor][7]<row[10])):
                raise ValueError('early overwrite')
            holds.append(row[10]-row[4])
            last=row[10]
    other.extend(range(cursor,count))
    def group(chunk):
        return dict(count=len(chunk),events=sum(f['events'] for f in chunk),
                    band_overlaps=sum(f['band_overlap'] is True for f in chunk),
                    unknown=sum(f['band_overlap'] is None for f in chunk),
                    write_us=stats([f['write_us'] for f in chunk]),
                    travel_px=stats([abs(f['dx']) for f in chunk]))
    result=dict(control=vm,manual=len(frames)-96,complete_passes=0 if vm else 16,
                holds_us=None if vm else stats(holds),automatic=group(frames[:96]),drag=group(frames[96:]),
                frames=frames,chunks=count,other=other,intersections=intersections,
                uncertain=uncertain,visibility_verified=False)
    if 'pro121-launch' in text:
        from pro121_launch import check
        result['launch']=check(text,writes,frames,vm)
    if diagonal:
        result['diagonal']=dict(manual=sum(bool(f['dx'] and f['dy']) for f in frames[96:]),
                                after_write_us=stats([f['after_write_us'] for f in frames]))
    if has_coverage(text):
        if not diagonal:
            raise ValueError('unexpected sustained profile')
        result['guard']=coverage(text,result,writes,begin,end,vm)
    from pro121_turn import TAGS,review
    if any(tag in text for tag in TAGS):
        if 'guard' not in result:
            raise ValueError('missing session for drag history')
        result['turn']=review(text,result,writes,vm)
    if large and 'turn' not in result:
        raise ValueError('missing large drag evidence')
    return result
