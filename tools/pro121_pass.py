"""Check the guarded Help trace against the actual physical write extents."""
import re
from pro121_burst_trace import stats, consistent

DESKTOP = 'pro121-pass-desktop: count=16 complete=1'


def records(text, tag, size):
    lines = [line for line in text.splitlines() if line.startswith(tag)]
    if len(lines)!=text.count(tag) or any(not re.fullmatch(tag+rf'(?: [0-9]{{1,20}}){{{size}}}',s) for s in lines):
        raise ValueError('malformed '+tag)
    return [list(map(int,s.split()[1:])) for s in lines]


def stamp(s,vm):
    a,b,line,f,g=s
    if not (0<a<=b and line<1646 and max(f,g)<2**32 and (g-f)%2**32<=1):
        raise ValueError('invalid write sample')
    if vm and (a!=b or line or f or g):
        raise ValueError('physical observation in control')
    return s


def check_distance(start,end,distance,polls,vm):
    a,b,line,f,g=stamp(start,vm)
    c,d,last,h,j=stamp(end,vm)
    if vm:
        if start!=end or distance or polls!=1:
            raise ValueError('invalid VM stop')
        return
    # Derive the next leading edge strictly after the anchor. The frame
    # counter boundary may differ from the scanline wrap.
    lead=320-line
    if lead<=0:
        lead+=1646
    edges=(h-f)%2**32
    if (not 2<=polls<=8192 or f!=g or h!=j or max(b-a,d-c)>50 or
            c<b or d-a>45000 or not max(1654,lead+776)<=distance<4938 or
            (line+distance)%1646!=last or edges not in (distance//1646,distance//1646+1) or
            (distance-1)*5440*998>(d-a+1)*537000 or
            (distance+1)*5440*1002<(c-b-1)*537000):
        raise ValueError('incomplete or contradictory stop pass')


def inspect(text,launches,merge,vm):
    if text.count('pro121-pass-desktop:')!=1 or DESKTOP not in text.splitlines() or not merge:
        raise ValueError('missing guarded desktop')
    [meta]=records(text,'pro121-pass:',10)
    control,owner,begin,end,count,n,*errors=meta
    stops=records(text,'pro121-stop:',14)
    writes=records(text,'pro121-write:',17)
    if (control!=int(vm) or not owner or not 0<begin<=launches[0][3] or end<launches[-1][-1] or
            any(errors) or n!=16 or len(stops)!=16 or not 1<=count==len(writes)<=8192):
        raise ValueError('incomplete write trace')
    last=begin
    unknown,intersections=[],[]
    for idx,row in enumerate(writes):
        i,pid,kind,x,y,w,h=row[:7]
        a,b,lo,f,g=stamp(row[7:12],vm)
        c,d,hi,j,k=stamp(row[12:],vm)
        if (i!=idx or not 1<=kind<=5 or not w or not h or x+w>2560 or y+h>1600 or
                x>=1312 or y>=1088 or x+w<=256 or y+h<=320 or not last<=a<=b<=c<=d<=end):
            raise ValueError('unmatched extent, target or clock')
        last=d
        if vm:
            continue
        if (f!=g or j!=k or max(b-a,d-c)>50 or d-a>=16000 or (j-f)%2**32>1 or
                not consistent(lo,hi,c-b-1,d-a+1)):
            unknown.append(i)
        elif any(y<=(lo+q)%1646<y+h for q in range((hi-lo)%1646+1)):
            intersections.append(i)
    strips,other,delays,per_strip,guards=[],[],[],[],[]
    cursor=0
    for i,r in enumerate(launches):
        # A completed syscall for a 1056x96 strip consists of six chunks
        # of 15 rows and one of 6, from the kernel's 64 KiB staging limit.
        while cursor<count and writes[cursor][13]<=r[8]:
            other.append(cursor)
            cursor+=1
        if i in merge['held']:
            continue
        first=cursor
        while cursor<count and writes[cursor][7]<=r[9]:
            cursor+=1
        if cursor-first<56 or (cursor-first!=56 and i not in merge['repairs']):
            raise ValueError('missing or unexpected write during scripted upload')
        base=cursor-56
        other.extend(range(first,base))
        for strip in range(8):
            offset=base+7*strip
            for part in range(7):
                chunk=writes[offset+part]
                y=320+strip*96+part*15
                if (chunk[1:7]!=[owner,3,256,y,1056,6 if part==6 else 15] or
                        chunk[7]<r[8] or chunk[13]>r[9]):
                    raise ValueError('strip owner, bounds or ordering')
            start,end_chunk=writes[offset][7:12],writes[offset+6][12:]
            span=end_chunk[1]-start[0]+1
            strips.append(span)
            per_strip.append(dict(generation=i+1,strip=strip,first_chunk=offset,
                                  begin_us=start[0],end_us=end_chunk[1],
                                  start_line=None if vm else start[2],
                                  end_line=None if vm else end_chunk[2]))
        if i%6!=5:
            continue
        s=stops[i//6]
        generation,index,polls,distance=s[:4]
        start,finish=s[4:9],s[9:]
        check_distance(start,finish,distance,polls,vm)
        until=launches[i+1][3] if i<95 else end
        if (generation!=i+1 or index!=cursor or start[0]<r[-1] or finish[1]>until or
                (cursor<count and writes[cursor][7]<finish[1])):
            raise ValueError('overwritten or misplaced stop')
        delays.append(finish[1]-start[0])
        guards.append(dict(generation=generation, after_chunks=index, polls=polls,
                           lines=distance, ordered_to_release_us=finish[1]-r[10],
                           frame_delta=(finish[3]-start[3])%2**32))
    other.extend(range(cursor,count))
    if len(strips)!=8*merge['copies']:
        raise ValueError('incomplete scripted strip set')
    return dict(control=vm, chunks=count, strips=len(strips), strip_us=stats(strips),
                other=other, unknown=unknown, intersections=intersections,
                per_strip=per_strip, guards=guards,
                complete_passes=0 if vm else len(delays), wait_us=None if vm else stats(delays),
                panel_visibility_verified=False)
