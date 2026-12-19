"""Strict isolated Haswell vector receipts. Observations never grant ownership."""
import base64
import re
import struct
from haswell_backing_audit import plane_extent,ggc_fields,pte_fields,fence_fields,fence_candidates

FIELDS=('gpu rev sub mmio_lo mmio_hi ap_lo ap_hi cmd pm host ggc bdsm bgsm tolud gpu_ggc gpu_bdsm pch disparb '
        'control stride linoff surf offset source live control2 surf2 well0 well1 well2 well3 '
        'fb_count va pa width height pitch span mem_base mem_len mem_type pages entries bpp color classification contiguous mmio_safe firmware stolen_reserved').split()
META='<50Q16Q3Q4I'

def endpoint(values):
    e=dict(zip(FIELDS,values))
    if len(values)!=50 or any(x>0xffffffff for x in values[:31]):raise ValueError('endpoint width')
    if (e['gpu'],e['rev'],e['sub'],e['host'],e['pch'])!=(0x0a268086,0x03000009,0x011a106b,0x0a048086,0x9c438086):raise ValueError('identity')
    if e['mmio_hi'] or e['mmio_lo']&0x3fffff!=4 or not e['mmio_lo']&~15 or e['mmio_safe']!=1 or e['firmware']!=1 or not e['cmd']&2 or e['cmd']>65535 or e['pm']>65535 or e['pm']&3:raise ValueError('access')
    if any(e['well'+str(i)]==0xffffffff or not e['well'+str(i)]&(1<<30) for i in range(4)):raise ValueError('well')
    if e['contiguous']!=1 or not 1<=e['entries']<=4096 or not 0xffff800000000000<=e['va']<2**64-e['span'] or e['span']>4096*4096-(e['va']&4095) or e['pages']!=((e['va']&4095)+e['span']+4095)//4096:raise ValueError('mapping')
    if e['classification'] not in (1,2) or e['mem_type']!=(7 if e['classification']==1 else 1) or not e['mem_base']<=e['pa']<e['pa']+e['span']<=e['mem_base']+e['mem_len']<2**64 or e['stolen_reserved'] not in (0,1):raise ValueError('memory classification')
    sample=dict(state=1,reads=9,raw=values[18:27],framebuffer=values[31:38],bpp=e['bpp'],color=[(e['color']>>(8*i))&255 for i in range(7)],pci=[e['ap_lo'],e['ap_hi'],e['ap_lo'],e['ap_hi']])
    if e['color']>>56:raise ValueError('color padding')
    extent=plane_extent(sample);gc=ggc_fields(e['ggc']&65535)
    if e['gpu_ggc']&65535!=gc['raw'] or gc['ggms'] not in (1,2) or not 1<=gc['gms']<=16 or e['bdsm']&0xfff00000!=e['gpu_bdsm']&0xfff00000:raise ValueError('Haswell GGC')
    table=gc['table_bytes_candidate'];start=e['bdsm']&0xfff00000;end=start+gc['stolen_bytes_candidate'];bgsm=e['bgsm']&0xfff00000;top=e['tolud']&0xfff00000
    if not start or not bgsm or end>top or bgsm+table>top or (bgsm<end and start<bgsm+table) or (extent['offset']//4096+extent['pages'])*4>table:raise ValueError('stolen/table bounds')
    return e,extent,table,start,end


def canonical(data,size=None):
    b=base64.b64decode(data,validate=True)
    if (size is not None and len(b)!=size) or base64.b64encode(b).decode()!=data:raise ValueError('canonical bytes')
    return b


def backing_result(text):
    try:return _parse(text)
    except (ValueError,KeyError,IndexError,struct.error):return None


def _parse(text):
    lines=[x for x in text.splitlines() if x.startswith('hsw-backing:')]
    if len(lines)!=1:return None
    m=re.fullmatch(r'hsw-backing: v=([123]) status=([0-7]) count=(\d+) cap=1536 fences=(16|32) upper=(unknown|linux-model-32) swizzle=partial maps=(\d+) retained=([01]) offset=(\d+) bytes=(\d+) table=(\d+) stolen=(\d+),(\d+) limit_us=100000 writes=0 ownership=0',lines[0])
    if not m:return None
    version,status,count,fences=map(int,m.groups()[:4]);coverage=m[5]
    maps,retained,offset,size,table,start,end=map(int,m.groups()[5:])
    if fences!=(32 if version==3 else 16) or coverage!=('linux-model-32' if version==3 else 'unknown'):return None
    cpu=version>=2;meta_format=f'<50Q{fences}Q3Q{5 if cpu else 4}I';base=50+fences
    if count>1536 or maps>10 or any(x>=2**64 for x in (offset,size,table,start,end)):return None
    metas={};vectors={}
    for line in text.splitlines():
        if not line.startswith(('hsw-backing-meta:','hsw-backing-ptes:')):continue
        m=re.fullmatch(r'hsw-backing-(meta|ptes): v=([123]) phase=([01]) data=([A-Za-z0-9+/]*={0,2})',line)
        if not m:return None
        kind,record_version,phase,data=m[1],int(m[2]),int(m[3]),m[4]
        if record_version!=version:return None
        target=metas if kind=='meta' else vectors
        if phase in target:return None
        b=canonical(data,struct.calcsize(meta_format) if kind=='meta' else None)
        if kind=='meta':target[phase]=list(struct.unpack(meta_format,b))
        else:
            if len(b)%4 or len(b)>1536*4:return None
            target[phase]=list(struct.unpack('<'+'I'*(len(b)//4),b))
    if metas.keys()!={0,1} or vectors.keys()!={0,1}:return None
    complete=text.count('laptop-capture: completed=yes\n')==1 and 'laptop-capture: completed=NO' not in text
    if status!=1:
        return dict(**({'source_version':version} if cpu else {}),status='REFUSED' if status==2 else 'FAILED',source_status=status,source_completed=False,hardware_authority=False,ownership=False,maps=maps,retained=bool(retained),observed_count=count,raw_metadata=[metas[0],metas[1]],partial_ptes=[vectors[0],vectors[1]],scope='Incomplete/refused readout, not backing acceptance')
    if retained or not count or not complete:return None
    samples=[]
    for phase in (0,1):
        v=metas[phase];raw=vectors[phase];e,extent,tt,ss,se=endpoint(v[:50])
        raw_fences=v[50:base];begin,finish,digest=v[base:base+3];reads,n,present,stolen=v[base+3:base+7]
        if cpu and (v[base+7]==0xffffffff or (phase and v[base+7]!=metas[0][base+7])):return None
        if (extent['pages'],extent['offset'],extent['span'],tt,ss,se)!=(count,offset,size,table,start,end) or n!=count or len(raw)!=count or reads!=count+6*fences+cpu:return None
        if not 0<begin<finish<2**64 or finish-begin>100000:return None
        if any((f&0xffffffff)==0xffffffff or f>>32==0xffffffff for f in raw_fences):return None
        for f in raw_fences:fence_fields(f) # Raw field preservation, no unique/upper-fence assertion.
        h=14695981039346656037
        for word in raw:
            for byte in word.to_bytes(4,'little'):h=((h^byte)*1099511628211)&((1<<64)-1)
        pages=[pte_fields(p)['address_candidate'] for p in raw]
        if h!=digest or present!=sum(p is not None for p in pages) or stolen!=sum(p is not None and start<=p<end for p in pages):return None
        if samples and (metas[0][:base]!=v[:base] or vectors[0]!=raw or begin<samples[0]['pm_us'][1] or begin-samples[0]['pm_us'][1]>100000):return None
        samples.append(dict(endpoint=e,raw_endpoint=v[:50],fences=raw_fences,pm_us=[begin,finish],hash=digest,window_reads=reads,present=present,stolen_candidates=stolen,ptes=raw,address_candidates=pages))
    ptepages=((offset//4096*4&4095)+count*4+4095)//4096
    if maps!=2*(ptepages+2+cpu) or (cpu and ptepages>2):return None
    candidates=fence_candidates(samples[0]['fences'],extent,e['pitch'])
    return dict(**({'source_version':version,'tilectl_raw':[metas[0][base+7],metas[1][base+7]],'tilectl_scope':'Raw CPU/aperture observations only; not full-path consistency'} if cpu else {}),all_present=all(s['present']==count for s in samples),all_stolen_candidates=all(s['stolen_candidates']==count for s in samples),stolen_range_reserved=bool(e['stolen_reserved']),lower_fence_candidates=[i for i in candidates['matches'] if i<16],display_swizzle_bit=bool(e['disparb']&(1<<13)),status='OBSERVED',source_status=1,source_completed=True,count=count,maps=maps,retained=False,offset=offset,bytes=size,table_bytes=table,stolen_bounds=[start,end],samples=samples,**({'linux_model_unique_candidate':candidates['unique_candidate'],'reference_count_discrepancy_resolved':False,'linux_model_fence_candidates':candidates['matches']} if version==3 else {}),upper_fences='observed-under-linux-model' if version==3 else 'unknown',swizzle='partial',unique_fence_proven=False,hardware_authority=False,ownership=False,acceptance=False,scope='Exact Haswell Linux-model32 fence observations only; Intel count discrepancy, GT/full swizzle and ownership remain unresolved' if version==3 else 'Exact Haswell full GGTT vectors and documented lower fences only; upper fences/full swizzle/firmware exclusion/pinning unknown; original RC6 acceptance separate')


def slot_observation(text):
    """Decode only the complete Air6,1 v4 survey. Empty slots convey no grant."""
    from haswell_layout_proposal import layout_proposal
    layout_proposal(text)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith("hsw-slots:")]
    steps = [line for line in lines if line.startswith("hsw-slots-progress:")]
    if len(rows) != 1 or steps != [
        f"hsw-slots-progress: read-only pass={i}/2 no input required" for i in (1, 2)
    ] or not lines.index(steps[1]) < lines.index(rows[0]) < lines.index("laptop-capture: completed=yes"):
        raise ValueError("missing, duplicate or out-of-order slot observation")
    match = re.fullmatch(
        r"hsw-slots: v=1 pages=1184 passes=2 reads=4736 maps=8 retained=0 elapsed_us=([1-9][0-9]{0,5}) "
        r"occupied0=([0-9]{1,4}) present0=([0-9]{1,4}) occupied1=([0-9]{1,4}) present1=([0-9]{1,4}) writes=0 ownership=0",
        rows[0])
    if not match:
        raise ValueError("invalid slot observation")
    elapsed, a, pa, b, pb = map(int, match.groups())
    if elapsed > 100000 or not (pa <= a <= 1184 and pb <= b <= 1184):
        raise ValueError("slot timing or occupancy outside bounds")
    return dict(elapsed_us=elapsed, occupied=[a, b], present=[pa, pb],
                both_zero=(a == b == 0), ownership=False, hardware_authority=False)


def table_observation(text):
    """Require the v4 slot counts and both matching v5 full-table reads."""
    slots = slot_observation(text)
    lines = text.splitlines()
    records = [line for line in lines if line.startswith(("hsw-table", "hsw-range"))]
    if len(records) != 7 or records[:2] != [
        f"hsw-table-progress: pass={i}/2 read-only GGTT; no input required" for i in (1, 2)
    ] or not (next(i for i, line in enumerate(lines) if line.startswith("hsw-slots:"))
              < lines.index(records[0]) < lines.index(records[-1]) < lines.index("laptop-capture: completed=yes")):
        raise ValueError("incomplete or out-of-order GGTT observation")
    match = re.fullmatch(
        r"hsw-table: v=1 entries=524288 passes=2 maps=1024 retained=0 us0=([0-9]{1,7}) us1=([0-9]{1,7}) "
        r"suffix=([0-9]{1,6}) last=([0-9]{1,10}) writes=0 ownership=0", records[-1])
    if not match:
        raise ValueError("invalid GGTT summary")
    t0, t1, suffix, last = map(int, match.groups())
    if not (0 < t0 <= 2000000 and 0 < t1 <= 2000000 and 1055 <= suffix < 524288 and last < 0xffffffff):
        raise ValueError("GGTT timing or suffix out of bounds")
    ranges = []
    first = backing_result(text)["samples"][0]["ptes"][0]
    for index, (start, end) in enumerate(((65536, 262144), (262144, 524288), (81920, 83104), (83968, 85152))):
        match = re.fullmatch(
            f"hsw-range: start={start} end={end} " +
            r"zero=([0-9]{1,6}) invalid=([0-9]{1,6}) page0=([0-9]{1,6}) longest=([0-9]{1,6}) "
            r"fit0=([0-9]{1,6}) fit1=([0-9]{1,6})", records[2+index])
        if not match:
            raise ValueError("invalid GGTT range")
        zero, invalid, page0, longest, a, b = map(int, match.groups())
        count = end-start
        fits = [x for x in (a,b) if x]
        if (zero+invalid+page0 > count or longest > zero or bool(longest) != bool(zero)
                or (b and (not a or b < a+1184)) or len(fits)*1184 > zero
                or any(x % 64 or x < start or x+1184 > end for x in fits)
                or (fits and longest < 1184) or (longest >= 1247 and not fits)):
            raise ValueError("inconsistent GGTT counts")
        if index >= 2 and (count-zero != slots["occupied"][index-2]
                           or count-zero-invalid != slots["present"][index-2]):
            raise ValueError("slot census mismatch")
        tail = max(0, end-max(start,suffix))
        if tail and (longest if not last else invalid if not last & 1 else page0 if last == first
                     else count-zero-invalid-page0) < tail:
            raise ValueError("suffix conflicts with GGTT range")
        ranges.append(dict(start=start, end=end, zero=zero, invalid=invalid,
                           same_as_first=page0, longest_zero=longest, aligned_fits=fits))
    return dict(pass_us=[t0,t1], suffix_start=suffix, last_pte=last, first_pte=first,
                ranges=ranges, ownership=False, hardware_authority=False)


def route_observation(text):
    """Decode two matched snapshots. Counter progress is observational only."""
    table = table_observation(text)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith("hsw-route")]
    start = next(i for i, line in enumerate(lines) if line.startswith("hsw-table:")) + 1
    if len(rows) != 14 or lines[start:start+14] != rows or start+14 > lines.index("laptop-capture: completed=yes"):
        raise ValueError("missing or misplaced route records")
    raw = []
    for row in rows[:-1]:
        pair = re.fullmatch(rf"hsw-route-pair: i={len(raw)} a=([0-9]{{1,10}}) b=([0-9]{{1,10}})", row)
        if not pair:
            raise ValueError("bad route control pair")
        raw.extend(map(int, pair.groups()))
    summary = re.fullmatch(r"hsw-route: v=1 matched=26 frame0=([0-9]{1,10}) frame1=([0-9]{1,10}) "
                           r"us=([0-9]{1,10}) writes=0 ownership=0", rows[-1])
    control = backing_result(text)["samples"][0]["endpoint"]["control"]
    if (not summary or max(raw) >= 0xffffffff or raw[3] >> 30 != 3 or not raw[7] >> 31
            or raw[7] & 0x3000 or raw[8] != control or not raw[20] >> 31):
        raise ValueError("inconsistent pipe A route")
    first, last, us = map(int, summary.groups())
    if max(first, last) > 0xffffffff or us < sum(table["pass_us"]):
        raise ValueError("invalid frame sample")
    delta = (last-first) & 0xffffffff
    enabled = [i for i in (*range(4,14), *range(17,25)) if raw[i] >> 31]
    sole = (enabled == [7,8,20] and not any(x >> 30 for x in raw[:3])
            and not any(x & 0x27 for x in raw[14:17]) and bool(raw[25] >> 31))
    return dict(controls=raw, sole_sampled_path=sole, frames=[first,last], delta=delta,
                elapsed_us=us, estimated_hz=delta*1000000/us, ownership=False, hardware_authority=False)


def physical_observation(text):
    """Reconstruct the matched GGTT when it fits the bounded span log."""
    route_observation(text)
    backing = backing_result(text)
    table = table_observation(text)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(("hsw-span", "hsw-physical"))]
    start = next(i for i, line in enumerate(lines) if line.startswith("hsw-route:")) + 1
    if not rows or lines[start:start+len(rows)] != rows or start+len(rows) > lines.index("laptop-capture: completed=yes"):
        raise ValueError("missing or misplaced physical report")
    summary = re.fullmatch(r"hsw-physical: v=1 runs=([0-9]{1,6}) absent=([0-9]{1,6}) outside=([0-9]{1,6}) "
                           r"first=([0-9]{1,6}) linear=([0-9]{1,6}) writes=0 ownership=0", rows[-1])
    if not summary:
        raise ValueError("bad physical summary")
    runs, absent, outside, first, linear = map(int, summary.groups())
    n = 524288
    if (not 1 <= runs <= n or len(rows)-1 != min(runs,48) or absent+outside+linear > n
            or not linear <= first <= n-outside or (not outside and first != n)):
        raise ValueError("inconsistent physical bounds")
    words, spans = [], []
    for row in rows[:-1]:
        m = re.fullmatch(r"hsw-span: start=([0-9]{1,6}) end=([0-9]{1,6}) raw=([0-9]{1,10}) step=(0|4096)", row)
        if not m:
            raise ValueError("bad physical span")
        i, end, raw, step = map(int,m.groups())
        if i != len(words) or not i < end <= n or raw+(end-i-1)*step >= 0xffffffff:
            raise ValueError("bad physical span bounds")
        spans.append([i,end,raw,step])
        words.extend(raw+j*step for j in range(end-i))
    if (len(words) == n) != (runs <= 48) or n-len(words) < runs-len(spans):
        raise ValueError("physical coverage mismatch")
    visible = backing["samples"][0]["ptes"]
    if words[:len(visible)] != visible[:len(words)]:
        raise ValueError("physical spans disagree with visible surface")
    lo, hi = backing["stolen_bounds"]
    a = b = prefix = 0
    index = n
    for i, word in enumerate(words):
        pa = (word & 0xfffff000) | ((word & 0x7f0) << 28)
        if not word & 1:
            a += 1
        elif not lo <= pa < hi:
            b += 1
            index = min(index,i)
        elif i == prefix and pa == lo+4096*i:
            prefix += 1
    if (not a <= absent <= a+n-len(words) or not b <= outside <= b+n-len(words)
            or min(first,len(words)) != min(index,len(words)) or min(linear,len(words)) != prefix):
        raise ValueError("physical counts disagree with spans")
    complete = len(words) == n
    if complete:
        suffix = table["suffix_start"]
        if words[suffix-1] == table["last_pte"] or any(w != table["last_pte"] for w in words[suffix:]):
            raise ValueError("physical suffix mismatch")
        for r in table["ranges"]:
            part = words[r["start"]:r["end"]]
            if (part.count(0) != r["zero"] or part.count(words[0]) != r["same_as_first"]
                    or sum(1 for w in part if w and not w & 1) != r["invalid"]):
                raise ValueError("physical range mismatch")
    return dict(runs=runs, spans=spans, reconstructed=complete, absent=absent, outside_stolen=outside,
                first_outside=None if first == n else first, linear_pages=linear,
                fence_zero_linear=linear >= 4096, ownership=False, hardware_authority=False)


def ram_observation(text):
    """PMM tags and free candidates at observation time, never a reservation."""
    physical = physical_observation(text)
    lo, hi = backing_result(text)["stolen_bounds"]
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(("hsw-ram", "hsw-free"))]
    start = next(i for i, line in enumerate(lines) if line.startswith("hsw-physical:")) + 1
    if len(rows) != 2 or lines[start:start+2] != rows or start+2 > lines.index("laptop-capture: completed=yes"):
        raise ValueError("missing or misplaced allocator report")
    tags = ("free","reserved","general","heap","pt","user","stack","dma","unknown")
    match = re.fullmatch(r"hsw-ram: v=1 external=([0-9]{1,12}) pages=([0-9]{1,4}) kind=([0-9])" +
                         "".join(" "+tag+r"=([0-9]{1,4})" for tag in tags), rows[0])
    pair = re.fullmatch(r"hsw-free: pages=1184 a=([0-9]{1,10}) b=([0-9]{1,10}) allocated=0 writes=0 ownership=0", rows[1])
    if not match or not pair:
        raise ValueError("bad allocator report")
    external, pages, kind, *counts = map(int,match.groups())
    end = external+pages*4096
    suffix = 8193+pages
    if (not 2 <= pages <= 4096 or sum(counts) != pages or not 0 < external < 1 << 39 or external % 4096
            or lo < 1 << 31 or hi-lo != 8192*4096 or (external < hi and lo < end)):
        raise ValueError("allocator geometry mismatch")
    raw = (external & 0xfffff000) | ((external >> 28) & 0x7f0) | 1
    if physical["spans"] != [[0,8192,lo+1,4096], [8192,8193,lo+1,0],
                              [8193,suffix,raw,4096], [suffix,524288,lo+1,0]]:
        raise ValueError("allocator report disagrees with inherited references")
    a,b = map(int,pair.groups())
    if b and (not a or b <= a):
        raise ValueError("duplicate or unordered candidates")
    candidates = [pa for pa in (a,b) if pa]
    for pa in candidates:
        if (pa % 0x800000 or pa < 0x10000000 or pa+1184*4096 > 0x80000000
                or (pa < end and external < pa+1184*4096)):
            raise ValueError("candidate outside envelope or already referenced")
    return dict(external_range=[external,end], external_pages=pages, limine_type=kind, tags=dict(zip(tags,counts)),
                free_candidates=candidates, allocated=False, hardware_authority=False, ownership=False)


def copy_observation(text):
    """Check private CPU copy evidence independently of GPU ownership."""
    ram = ram_observation(text)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith("hsw-copy")]
    start = _timing_start(lines)
    if any(line.startswith(("hsw-timing","hsw-flush")) for line in lines):
        _flush_rows(lines)
        start += 13
    if len(rows) != 1 or lines[start:start+1] != rows or start >= lines.index("laptop-capture: completed=yes"):
        raise ValueError("missing or misplaced CPU copy result")
    retained = any(line.startswith(("hsw-power: v=4 ", "hsw-power: v=5 ")) for line in lines)
    release_count = 0 if any(line.startswith(("hsw-power: v=6 ", "hsw-power: v=7 ")) for line in lines) else 2 if retained else 3
    match = re.fullmatch(r"hsw-copy: v=1 a=([0-9]{1,10}) b=([0-9]{1,10}) src=([0-9]{1,10}) full_us=([0-9]{1,12}) "
                         f"tiles=1056,1056,4,5,1 guards=3 matched=2 released={release_count} gpu_writes=0 ownership=0",rows[0])
    if not match:
        raise ValueError("invalid CPU copy result")
    a,b,src,elapsed = map(int,match.groups())
    if ([a,b] != ram["free_candidates"] or src != b+0x800000 or src+1184*4096 > 0x80000000
            or ram["tags"]["reserved"] != ram["external_pages"] or not 0x80000000 <= ram["external_range"][0] < 1 << 32):
        raise ValueError("CPU buffers disagree with allocator evidence")
    return dict(buffers=[a,b], source=src, two_full_copies_us=elapsed, tile_counts=[1056,1056,4,5,1],
                released=release_count, gpu_writes=0, hardware_authority=False, ownership=False)


def flush_observation(text):
    """Private RAM timing against pipe A. No flip, latency or ownership claim."""
    copy_observation(text)
    return _flush_rows(text.splitlines())


def _flush_rows(lines):
    rows = [line for line in lines if line.startswith(("hsw-timing","hsw-flush"))]
    start = _timing_start(lines)
    if (len(rows) != 13 or start+13 >= len(lines) or lines[start:start+13] != rows
            or not lines[start+13].startswith("hsw-copy:")):
        raise ValueError("missing or misplaced timing records")
    samples = []
    for i,row in enumerate(rows[:-1]):
        sample = re.fullmatch(f"hsw-timing: i={i} us=([1-9][0-9]{{0,6}})",row)
        if not sample:
            raise ValueError("invalid private copy timing")
        samples.append(int(sample[1]))
    summary = re.fullmatch(r"hsw-flush: v=1 wb=3 samples=12 lines=67584 delta=([0-9]{1,3}) "
                           r"crossed=([0-9]{1,2}) window_us=([1-9][0-9]{0,6}) gpu_writes=0 ownership=0",rows[-1])
    if not summary:
        raise ValueError("invalid private cache report")
    delta,crossed,window = map(int,summary.groups())
    if not (11 <= delta <= 120 and crossed <= 12 and sum(samples[:-1]) <= window
            and window+samples[-1] <= 1000000):
        raise ValueError("inconsistent private timing")
    return dict(samples_us=samples, max_us=max(samples), mean_us=sum(samples)/12,
                frame_delta=delta, window_us=window, estimated_period_us=window/delta,
                crossed=crossed, gpu_writes=0, ownership=False, hardware_authority=False)

def _timing_start(lines):
    start = next(i for i,line in enumerate(lines) if line.startswith("hsw-free:"))+1
    if any(line.startswith("hsw-gt") for line in lines):
        _gt_rows(lines,start)
        start += 1
    return start


def _gt_rows(lines,start):
    rows = [line for line in lines if line.startswith("hsw-gt")]
    if (len(rows) != 2 or lines[start] != rows[0] or start+15 >= len(lines)
            or lines[start+15] != rows[1] or start+15 >= lines.index("laptop-capture: completed=yes")):
        raise ValueError("misplaced GT preflight records")
    values = []
    for phase,row in enumerate(rows):
        m = re.fullmatch(f"hsw-gt: v=1 phase={phase} " +
                         r"request=([0-9]{1,10}) ack=([0-9]{1,10}) asls=([0-9]{1,10}) swsci=([0-9]{1,10}) "
                         r"maps=4 retained=0 writes=0 ownership=0",row)
        if not m:
            raise ValueError("invalid GT preflight")
        values.append(tuple(map(int,m.groups())))
    if values[0] != values[1] or max(values[0]) >= 0xffffffff:
        raise ValueError("unstable or invalid GT observation")
    return values[0]


def gt_observation(text):
    """Read-only evidence. Zero endpoints do not exclude another requester."""
    flush_observation(text)
    lines = text.splitlines()
    start = next(i for i,line in enumerate(lines) if line.startswith("hsw-free:"))+1
    request,ack,asls,swsci = _gt_rows(lines,start)
    if backing_result(text)["samples"][0]["endpoint"]["mmio_lo"] != 0xb0000004:
        raise ValueError("wrong Air GT BAR")
    return dict(request=request, ack=ack, asls=asls, swsci=swsci, maps=8,
                both_zero=not (request or ack), writes=0, ownership=False, hardware_authority=False)


def opregion_observation(text):
    """Retain only advertised fields. Missing mailboxes have no observed value."""
    gt = gt_observation(text)
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith("hsw-opregion")]
    start = next(i for i,line in enumerate(lines) if line.startswith("hsw-gt: v=1 phase=1"))+1
    if (gt["asls"] != 0x8cd18190 or gt["swsci"] != 0x8000 or len(rows) != 1
            or lines[start:start+1] != rows or start >= lines.index("laptop-capture: completed=yes")):
        raise ValueError("missing or mismatched firmware observation")
    match = re.fullmatch(r"hsw-opregion: v=1 base=([0-9]{1,20}) length=([0-9]{1,20}) "
                         r"version=([0-9]{1,10}) boxes=([0-9]{1,2}) reads=([0-9]{1,2}) "
                         r"fields=([0-9]{1,10}(?:,[0-9]{1,10}){5}) maps=2 checks=3 retained=0 writes=0 ownership=0",rows[0])
    if not match:
        raise ValueError("invalid firmware observation")
    base,length,version,boxes,reads = map(int,match.groups()[:5])
    values = list(map(int,match[6].split(",")))
    bits = (1,1,1,2,4,4)
    names = ("drdy","csts","cevt","scic","ardy","aslc")
    if (base > 0x8cd18000 or not gt["asls"]+8192 <= base+length < 1 << 64
            or version >> 24 not in (1,2) or boxes > 31 or max(values) >= 0xffffffff
            or reads != 7+sum(bool(boxes & b) for b in bits)
            or any(value and not boxes & bit for value,bit in zip(values,bits))):
        raise ValueError("inconsistent firmware header or mailbox coverage")
    fields = {name:value if boxes & bit else None for name,value,bit in zip(names,values,bits)}
    return dict(nvs=[base,base+length], version=version, mailboxes=boxes, fields=fields,
                reads_per_pass=reads, writes=0, ownership=False, hardware_authority=False)


def _desktop_service_interval(text):
    """Validate service lifetime and a completed periodic USB write inside it."""
    lines = text.splitlines()
    def marker(prefix, pattern):
        rows = [line for line in lines if line.startswith(prefix)]
        m = re.fullmatch(pattern, rows[0]) if len(rows) == 1 else None
        if not m:
            raise ValueError("missing or invalid " + prefix)
        return int(m[1])
    start = marker("air61-system:", r"air61-system: pid=[1-9][0-9]* services=[37] ready=1 start_us=([0-9]+)")
    end = marker("air61-system-end:", r"air61-system-end: services=[37] retired=1 end_us=([0-9]+)")
    saves = []
    for row in lines:
        if not row.startswith("workspace-cost: version=3 name=session-"):
            continue
        m = re.fullmatch(r"workspace-cost: version=3 name=session-[ab]\.log start_us=(\d+) end_us=(\d+) bytes=[1-9]\d* .* failures=0 ok=1 valid=1", row)
        if not m:
            raise ValueError("failed periodic save")
        a,b = map(int,m.groups())
        if start < a < b < end:
            saves.append([a,b])
    if not saves or "periodic=paused" in text or "workspace-log: SAVE FAILED" in text:
        raise ValueError("no verified concurrent save")
    return start,end,saves


def _home_summary(text):
    rows = [row for row in text.splitlines() if row.startswith("air61-home:")]
    if not rows:
        return None
    m = re.fullmatch(r"air61-home: frames=(\d+) moves=(\d+) drops=(\d+) buttons=(\d+) elapsed_us=(\d+)", rows[0])
    if len(rows)!=1 or not m or not 1<=int(m[1])<=900:
        raise ValueError("invalid bounded Home summary")
    return tuple(map(int,m.groups()))


def desktop_home_observation(text):
    """Require the Home Text client, a drag and a successful save during the session."""
    lines = text.splitlines()
    start,end,saves = _desktop_service_interval(text)
    summary = _home_summary(text)
    if not summary or sum(row.startswith("air61-home-ready:") for row in lines)!=1:
        raise ValueError("missing Home desktop")
    opened = re.findall(r"^deskd: opened pid=([1-9]\d*) window=0 id=\d+ parent=0$",text,re.M)
    if len(opened)!=1 or not re.search(rf"^deskd: child-exit pid={opened[0]} status=0 tick=\d+$",text,re.M):
        raise ValueError("missing clean Home client exit")
    frames,moves,drops,buttons,elapsed = summary
    if not 2<=moves<=frames or not drops or buttons or not 14500000<=elapsed<=20000000:
        raise ValueError("incomplete Home drag")
    if not any(row.startswith(f"deskd: exited frames={frames} ") for row in lines):
        raise ValueError("Home frame mismatch")
    policy=[]
    for row in lines:
        if not row.startswith("workspace-present:"):
            continue
        m=re.fullmatch(r"workspace-present: retries=(\d+) forced=([01])",row)
        if not m or int(m[1])>40 or (int(m[1])==40)!=bool(int(m[2])):
            raise ValueError("invalid logger retry count")
        policy.append(int(m[1]))
    if len(policy)<len(saves):
        raise ValueError("missing workspace pacing evidence")
    ranges = []
    for row in lines:
        if not row.startswith("desktop-drag-range:"):
            continue
        m = re.fullmatch(r"desktop-drag-range: first=(\d+) last=(\d+) moves=(\d+) first_us=(\d+) last_us=(\d+)",row)
        if not m:
            raise ValueError("invalid Home movement range")
        first,last,count,a,b = map(int,m.groups())
        if not 1<=first<=last<=frames or not 1<=count<=last-first+1 or not start<a<=b<end:
            raise ValueError("out of bounds Home drag")
        ranges.append((a,b))
    if not ranges:
        raise ValueError("missing Home motion")
    overlap = any(a<last and b>first for a,b in saves for first,last in ranges)
    return dict(frames=frames,moves=moves,drops=drops,elapsed_us=elapsed,
                save_overlaps_drag=overlap, motion_intervals=ranges,
                start_us=start,end_us=end,saves=saves,retries=policy)


def desktop_service_observation(text):
    lines = text.splitlines()
    start,end,saves = _desktop_service_interval(text)
    auto = [row for row in lines if row.startswith("air61-auto:")]
    m = re.fullmatch(r"air61-auto: moves=(\d+) first_us=(\d+) last_us=(\d+) slow=(\d+) "
                     r"max_us=(\d+) gap_end_us=(\d+)", auto[0]) if len(auto)==1 else None
    if not m:
        raise ValueError("missing automatic motion")
    moves,first,last,slow,gap,gap_end = map(int,m.groups())
    if (not 2 <= moves < 900 or not start < first < last < end or not 0 <= slow < moves
            or not first <= gap_end-gap < gap_end <= last or bool(slow) != (gap>25000)
            or not any(first < a < b < last for a,b in saves)):
        raise ValueError("no verified save during automatic motion")
    return dict(start_us=start, end_us=end, saves=saves, auto_moves=moves, first_us=first,
                last_us=last, over_25ms=slow, max_gap_us=gap, gap_end_us=gap_end,
                worst_gap_overlaps_save=any(a<gap_end and b>gap_end-gap for a,b in saves))


def desktop_window_observation(text, *, drag=False):
    """Validate the client separately from the simulated or native display."""
    lines = text.splitlines()
    def one(prefix):
        rows = [(i, row) for i, row in enumerate(lines) if row.startswith(prefix)]
        if len(rows) != 1:
            raise ValueError("missing or duplicate " + prefix)
        return rows[0]

    opened, start = one("deskd: opened ")
    closed, end = one("deskd: child-exit ")
    summary, result = one("air61-drag:" if drag else "air61-window:")
    frames = 900 if drag and any(row.startswith("air61-system:") for row in lines) else 180
    cue = {}
    moves, releases = 179, 0
    if drag:
        match = re.fullmatch(f"air61-drag: frames={frames} " + r"moves=([0-9]{1,3}) releases=([0-9]{1,3}) reaped=1 errors=0", result)
        if not match or not 2 <= int(match[1]) < frames or not int(match[2]):
            raise ValueError("no completed window drag")
        moves, releases = map(int, match.groups())
        # Earlier captures predate the title-bar cue. When present, require
        # a prompted drop and a released button before accepting the trial.
        if any(row.startswith("air61-cue:") for row in lines):
            pos, row = one("air61-cue:")
            match = re.fullmatch(r"air61-cue: prompt_frame=(\d{1,3}) release_frame=(\d{1,3}) buttons=0", row)
            if not match or not closed < pos < summary or moves < 8:
                raise ValueError("invalid drag cue")
            prompt, release = map(int, match.groups())
            if not 8 <= prompt < release <= frames:
                raise ValueError("drag release outside cue interval")
            cue = dict(prompt_frame=prompt, release_frame=release)
    done, output = one("deskd: exited ")
    client = re.fullmatch(r"deskd: opened pid=([1-9][0-9]{0,19}) window=0 id=[0-9]+ parent=0", start)
    upload = re.fullmatch(f"deskd: exited frames={frames} " + r"fb_bytes=([0-9]{1,12})", output)
    if (not client or not re.fullmatch(rf"deskd: child-exit pid={client[1]} status=0 tick=[0-9]+", end)
            or (not drag and result != "air61-window: frames=180 moves=179 reaped=1 errors=0")
            or not upload or int(upload[1]) < (moves+1) * 600 * 320 * 4
            or not opened < closed < summary < done):
        raise ValueError("incomplete desktop window sweep")
    return dict(pid=int(client[1]), moves=moves, releases=releases, bytes_uploaded=int(upload[1]), reaped=True, **cue)


def desktop_trackpad_observation(text):
    """Require native controller evidence as well as compositor input."""
    lines = text.splitlines()
    rows = [row for row in lines if row.startswith("air61-input")]
    if len(rows) != 2:
        raise ValueError("missing or duplicate trackpad snapshots")
    home = _home_summary(text)
    ready = ([row for row in lines if row.startswith("air61-home-ready:")] if home else
             ["air61-drag-ready: click, drag left and right, then release"])
    before = re.fullmatch(r"air61-input: ready=1 slot=([1-9][0-9]?)", rows[0])
    after = re.fullmatch(r"air61-input-end: ready=1 slot=([1-9][0-9]?) motion=([1-9][0-9]{0,9}) "
                         r"buttons=([0-9]{1,10}) errors=0 malformed=0 overflows=0", rows[1])
    if (len(ready)!=1 or not before or not after or before[1] != after[1] or int(after[3]) < 2
            or "air61-fixture:" in text or not lines.index(rows[0]) <
            lines.index(ready[0]) <
            lines.index(rows[1])):
        raise ValueError("invalid native trackpad drag")
    client = desktop_home_observation(text) if home else desktop_window_observation(text, drag=True)
    return dict(client, slot=int(after[1]),
                motion=int(after[2]), buttons=int(after[3]))


def desktop_drag_timing(text):
    """Describe software input timing even if the release was not captured."""
    lines = text.splitlines()
    def unique(prefix, pattern):
        rows = [row for row in lines if row.startswith(prefix)]
        match = re.fullmatch(pattern, rows[0]) if len(rows) == 1 else None
        if not match:
            raise ValueError("missing or malformed " + prefix)
        return list(map(int, match.groups()))

    home = _home_summary(text)
    frames, moves, releases = home[:3] if home else unique("air61-drag:", r"air61-drag: frames=(\d+) moves=(\d+) releases=(\d+) reaped=1 errors=0")
    requests, ranges, stalls, dropped = unique("desktop-drag-trace:",
        r"desktop-drag-trace: requests=(\d+) ranges=(\d+) stalls=(\d+) dropped=(\d+)")
    expected = home[0] if home else 900 if any(row.startswith("air61-system:") for row in lines) else 180
    if requests != frames or frames != expected or not 0 <= ranges <= moves <= frames or stalls > moves:
        raise ValueError("inconsistent drag trace")
    result = dict(frames=frames, moves=moves, releases=releases, ranges=ranges,
                  movement_gaps_over_25ms=stalls, dropped=dropped)
    services = [row for row in lines if row.startswith("air61-service:")]
    if services:
        if services != [f"air61-service: checkpoints={2*frames}"]:
            raise ValueError("incomplete broker checkpoints")
        result["checkpoints"] = 2*frames
        ends = [i for i, row in enumerate(lines) if row.startswith("air61-input-end:")]
        if len(ends) != 1:
            raise ValueError("missing final input summary")
        lines = lines[ends[0]+1:]
        for key in ("queue-oldest", "queue-latest", "contact-dispatch-gap", "dispatch-to-rearm"):
            prefix = "input-timing: " + key
            count, mean, maximum = unique(prefix, prefix + r" count=(\d+) mean_us=(\d+) max_us=(\d+)")
            if mean > maximum or (not count and maximum):
                raise ValueError("inconsistent " + key)
            result[key] = dict(count=count, mean_us=mean, max_us=maximum)
    return result


def wake_observation(text, *, stationary=False):
    """A released observation can contain active queues. Never authorize a flip."""
    fw = opregion_observation(text)
    if (not gt_observation(text)["both_zero"] or fw["nvs"] != [0x8cd14000,0x8cd53000]
            or fw["version"] != 0x02000000 or fw["mailboxes"] != 31
            or any(value != 0 for value in fw["fields"].values())):
        raise ValueError("wake preflight mismatch")
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(("hsw-power","hsw-engine","hsw-arb"))]
    drag = "hsw-bind-progress: click the title bar, drag left and right, release" in lines
    power_progress = ("hsw-power-progress: wait for the window before dragging" if drag else
                      "hsw-power-progress: one temporary kernel wake request, no input required")
    cycle = [line for line in lines if line.startswith("hsw-stationary")]
    count = 3 if stationary == "three" else 1 if stationary is True else 0
    wake_writes = 2 + 2*count
    gaps = []
    if count:
        label = "three stationary wake cycles" if count == 3 else "stationary wake cycle"
        power_progress = f"hsw-power-progress: {label}, no input required"
        if len(cycle) != count or not rows or not rows[-1].startswith("hsw-power: v=5 "):
            raise ValueError("missing stationary cycle")
        for i,line in enumerate(cycle):
            prefix = f"n={i} " if count == 3 else ""
            m = re.fullmatch("hsw-stationary: " + prefix +
                             r"gap_us=(\d{6}) off_polls=(\d{1,4}) on_polls=(\d{1,4}) "
                             r"before=(\d{1,10}) after=(\d{1,10})", line)
            if not m:
                raise ValueError("invalid stationary record")
            us,drop,rise,before,after = map(int,m.groups())
            if not (200000 <= us <= 210000 and 1 <= drop <= 4096 and 1 <= rise <= 4096
                    and max(before,after) < 0xffffffff and lines.index(rows[0]) < lines.index(line) < lines.index(rows[-1])):
                raise ValueError("invalid stationary interval")
            gaps.append(dict(us=us,off_polls=drop,on_polls=rise,before=before,after=after))
    elif cycle:
        raise ValueError("unexpected stationary cycle")
    if (len(rows) != 12 or rows[0] != power_progress
            or not lines.index(next(x for x in lines if x.startswith("hsw-opregion:"))) < lines.index(rows[0])
            or lines.index(rows[-1]) >= lines.index("laptop-capture: completed=yes")):
        raise ValueError("missing or misplaced wake records")
    rings = []
    for phase in range(2):
        sample = []
        for i,base in enumerate((0x2000,0x12000,0x1a000,0x22000)):
            m = re.fullmatch(f"hsw-engine: pass={phase} base={base} " +
                             r"tail=([0-9]{1,10}) head=([0-9]{1,10}) start=([0-9]{1,10}) ctl=([0-9]{1,10})",
                             rows[1+phase*5+i])
            if not m or max(map(int,m.groups())) >= 0xffffffff:
                raise ValueError("engine sample")
            tail,head,start,ctl = map(int,m.groups())
            sample.append(dict(base=base,tail=tail,head=head,start=start,ctl=ctl,enabled=bool(ctl&1),
                               equal_offsets=(tail&0x1ffff8)==(head&0x1ffffc)))
        m = re.fullmatch(f"hsw-arb: pass={phase} raw=([0-9]{{1,10}})",rows[5+phase*5])
        if not m or int(m[1]) >= 0xffffffff or (phase and (sample != rings or int(m[1]) != arb)):
            raise ValueError("unstable wake sample")
        rings,arb = sample,int(m[1])
    desktop = rows[-1].startswith("hsw-power: v=7 ")
    motion = desktop or rows[-1].startswith("hsw-power: v=6 ")
    visible = motion or rows[-1].startswith("hsw-power: v=5 ")
    rehearsal = visible or rows[-1].startswith("hsw-power: v=4 ")
    parked = rehearsal or rows[-1].startswith("hsw-power: v=3 ")
    profile = "v=3 stage=observed maps=8 retired=8" if parked else "v=[12] stage=observed maps=7 retired=7"
    if rehearsal:
        profile = "v=4 stage=observed maps=11 retired=11"
    if visible:
        profile = "v=5 stage=observed maps=14 retired=14"
    if motion:
        profile = f"v={7 if desktop else 6} stage=observed maps=16 retired=16"
    sustained = desktop and drag and any(row.startswith("air61-system:") for row in lines)
    home = _home_summary(text) if sustained else None
    frames = home[0] if home else 900 if sustained else 180
    arms = frames+1 if motion else 2 if visible else 0
    writes = 4224 if motion else 2112 if rehearsal else 0
    m = re.fullmatch("hsw-power: " + profile + f" uncertain=0 writes={wake_writes} acked=1 "
                     r"samples=2 stable=1 released=1 restored=1 req=0 ack=0 thread=([0-9]{1,10}) "
                     r"polls=([0-9]{1,4}),([0-9]{1,4}) us=([0-9]{1,8}) display_writes=" + str(arms) + " ggtt_writes=" + str(writes) + " ownership=0",rows[-1])
    if not m:
        raise ValueError("wake handback")
    thread,on,off,elapsed = map(int,m.groups())
    if thread >= 0xffffffff or thread & 7 or not (1 <= on <= 4096 and 1 <= off <= 4096 and (14500000 <= elapsed <= 26005000 if sustained else 2800000 <= elapsed <= 8005000 if motion else 900000 <= elapsed <= 1505000 if visible else 1 <= elapsed <= 15000)):
        raise ValueError("invalid wake state or timing")
    acquisition = [line for line in lines if line.startswith("hsw-acquire")]
    if len(acquisition) != 1 or not lines.index(rows[0]) < lines.index(acquisition[0]) < lines.index(rows[1]):
        raise ValueError("missing or misplaced acquisition")
    match = re.fullmatch(r"hsw-acquire: first=([01]),([01]) last=1,1 thread=([0-9]{1,10}) ready=1", acquisition[0])
    if not match or int(match[3]) >= 0xffffffff or int(match[3]) & 7:
        raise ValueError("invalid acquisition")
    first = [int(match[1]), int(match[2])]
    if on == 1 and first != [1, 1]:
        raise ValueError("inconsistent acquisition polls")
    # Initial v13 receipts predate the extended BCS observation.
    parser = None
    bcs = [row for row in lines if row.startswith("hsw-bcs")]
    if bool(bcs) != (parked or rows[-1].startswith("hsw-power: v=2 ")):
        raise ValueError("BCS version mismatch")
    if bcs:
        if len(bcs) != 2:
            raise ValueError("incomplete BCS samples")
        for i,row in enumerate(bcs):
            m = re.fullmatch(f"hsw-bcs: pass={i} " + r"mode=(\d{1,10}) active=(\d{1,10}) "
                             r"instpm=(\d{1,10}) state=(\d{1,10}) batch=(\d{1,10})",row)
            if not m or not lines.index(rows[4+i*5]) < lines.index(row) < lines.index(rows[5+i*5]):
                raise ValueError("invalid BCS sample")
            words = list(map(int,m.groups()))
            if max(words) >= 0xffffffff or (i and words != previous):
                raise ValueError("unavailable or unstable BCS sample")
            previous = words
        parser = dict(zip(("mode","active","instpm","state","batch"),words))
        parser.update(idle_bit=bool(words[0]&512), stop_bit=bool(words[0]&256))
    park_rows = [row for row in lines if row.startswith("hsw-park")]
    parking = None
    if bool(park_rows) != parked:
        raise ValueError("BCS control profile mismatch")
    if parked:
        if (len(park_rows)!=2 or park_rows[0]!="hsw-park-progress: checking idle blitter for one disable until reset"
                or not lines.index(rows[0]) < lines.index(park_rows[0]) < lines.index(park_rows[1]) < lines.index(acquisition[0])):
            raise ValueError("invalid park ordering")
        m = re.fullmatch(r"hsw-park: attempts=1 verified=2 control=61440 fifo=([0-9]{1,10}) debug=0",park_rows[1])
        geometry = [(r["tail"],r["head"],r["start"],r["ctl"]) for r in rings]
        pos = rings[-1]["tail"]
        if (not m or int(m[1]) >= 0xffffffff or (int(m[1]) & 127) <= 20 or arb
                or not 0 < pos < 0x10000 or pos & 7
                or geometry != [(0,0,0,0)]*3+[(pos,pos,0x1ef0000,0xf001)]
                or [parser[k] for k in ("mode","active","instpm","state","batch")] != [512,pos,0,0,0]):
            raise ValueError("unverified BCS disable")
        parking = dict(position=pos,control=0xf000,verified=2,fifo=int(m[1]),command_submission=False,dma_retired=False)
    binding = None
    sequence = None
    motion_rows = [line for line in lines if line.startswith(("hsw-motion","hsw-desktop"))]
    if len(motion_rows) != int(motion):
        raise ValueError("motion profile mismatch")
    bind_rows = [row for row in lines if row.startswith("hsw-bind")]
    if bool(bind_rows) != rehearsal:
        raise ValueError("mapping profile mismatch")
    if rehearsal:
        copy = copy_observation(text)
        pa = copy["buffers"][0]
        progress = ("hsw-bind-progress: watch for teal, white border and orange square, then return"
                    if visible else "hsw-bind-progress: one off-screen mapping and restore, no flip")
        pages, retained = (2112, 3) if motion else (1056, 1)
        if motion:
            if desktop:
                progress = "hsw-bind-progress: watch the desktop pointer sweep, no input needed"
                window_progress = "hsw-bind-progress: watch the moving Type study window, no input needed"
                if drag:
                    window_progress = "hsw-bind-progress: click the title bar, drag left and right, release"
                if window_progress in lines:
                    progress = window_progress
                metric = re.fullmatch(r"hsw-desktop: v=1 second=343932928 pa=([0-9]{1,10}) " + f"frames={frames} "
                                      r"exited=1 clean=1 max_us=([1-9][0-9]{0,6}) guards=1", motion_rows[0])
            else:
                progress = "hsw-bind-progress: watch the orange bar for horizontal breaks or stutter"
                metric = re.fullmatch(r"hsw-motion: v=1 second=343932928 pa=([0-9]{1,10}) frames=180 "
                                      r"tiles=35904 max_us=([1-9][0-9]{0,6}) guards=1", motion_rows[0])
            if (not metric or int(metric[1]) != pa+0x800000 or copy["buffers"][1] != int(metric[1])
                    or int(metric[2]) > elapsed or lines.index(motion_rows[0])+1 != lines.index(bind_rows[1])):
                raise ValueError("invalid second slot or motion summary")
            sequence = dict(second_offset=328<<20, second_physical=int(metric[1]), frames=frames,
                            max_draw_flush_us=int(metric[2]))
            if desktop:
                sequence.update(desktop=True, exited=True, clean=True)
                if progress == window_progress:
                    sequence.update(window_trial=True, drag_trial=drag)
            else:
                sequence.update(tiles=35904)
        if (copy["released"] != 3-retained or pa & 0x7fffff or not 0x10000000 <= pa <= 0x80000000 - 1184*4096
                or bind_rows != [progress,
                                 f"hsw-bind: v=1 base=335544320 pa={pa} bound={pages} restored={pages} "
                                 f"invalidations=2 checked=1 retained={retained} display_writes={arms}"]
                or not lines.index(park_rows[0]) < lines.index(bind_rows[0]) < lines.index(bind_rows[1]) < lines.index(park_rows[1])):
            raise ValueError("incomplete mapping restoration")
        binding = dict(offset=320<<20,physical=pa,pages=pages,restored=True,invalidations=2,
                       retained_until_reset=True,translation_retirement_proven=False)
    flip_rows = [row for row in lines if row.startswith("hsw-flip")]
    if len(flip_rows) != arms:
        raise ValueError("unexpected flip count")
    flips = []
    for n,row in enumerate(flip_rows):
        m = re.fullmatch(f"hsw-flip: n={n} " + r"first=([0-9]{1,10}) latch=([0-9]{1,10}) last=([0-9]{1,10}) "
                         r"before=([0-9]{1,10}) after=([0-9]{1,10})", row)
        if not m or lines.index(row) != lines.index(bind_rows[1])-arms-int(motion)+n:
            raise ValueError("malformed flip record")
        first,latch,last,before,after = map(int,m.groups())
        hold = 3 if n == arms-1 else 0 if motion else 60
        if (max(last,after) >= 0xffffffff or not 1 <= latch-first <= 4 or last-latch < hold
                or last-first > hold+6 or after != before+1
                or (n and (first < flips[-1]["last"] or before != flips[-1]["after"]))):
            raise ValueError("invalid flip or restoration")
        flips.append(dict(first=first,latch=latch,last=last,before=before,after=after))
    if motion:
        gaps = [b["latch"]-a["latch"] for a,b in zip(flips,flips[1:])]
        if drag:
            # The first image can be intentionally held for operator input.
            sequence.update(first_interval=gaps[0], after_first_max_gap=max(gaps[1:]),
                            after_first_skipped=sum(g-1 for g in gaps[1:]))
        sequence.update(max_gap=max(gaps), missed_refreshes=sum(g-1 for g in gaps),
                        consecutive=all(g == 1 for g in gaps))
    return dict(**({"stationary":gaps[0] if count==1 else gaps} if count else {}),motion=sequence,flips=flips,binding=binding,parking=parking,bcs_writes=int(parked),bcs_parser=parser,first_request_ack=first,acquired_thread=int(match[3]),rings=rings,arb_mode=arb,arb_bit5=bool(arb&32),elapsed_us=elapsed,polls=[on,off],
                released=True,restored=True,wake_writes=wake_writes,display_writes=arms,ggtt_writes=writes,
                ownership=False,hardware_authority=False)
