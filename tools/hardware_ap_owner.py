"""Strict saved receipt validation for the isolated AP ownership diagnostic."""
import re

def ap_owner_result(text):
    return _parse_owner(text, 0x40651)


def air71_ap_result(text):
    """Require native Broadwell ownership and successful standalone capture."""
    lines = text.splitlines()
    if any(line.startswith(("ap-c3", "ap-package", "ap-platform")) for line in lines):
        return None
    if [line for line in lines if line.startswith("laptop-capture: completed=")] != ["laptop-capture: completed=yes"]:
        return None
    result = _parse_owner(text, 0x306d4)
    return result if result and result["mode"] == "native" else None


def _parse_owner(text, native_signature):
    lines=[s for s in text.splitlines() if s.startswith(('ap-owner:', 'ap-owner-cpu:'))]
    header=r'ap-owner: v=1 admitted=1 mode=(native|vm) cpus=([0-9]+) bsp=([0-9]+) mask=([0-9]+) method=(monitor-c1|pause) rounds=32 limit_us=20000 retained=yes'
    if len(lines)<3 or not (m:=re.fullmatch(header,lines[0])):return None
    mode,n,bsp,mask,method=m.groups();n,bsp,mask=map(int,(n,bsp,mask))
    if not 2<=n<=4 or not 0<=bsp<4 or mask.bit_count()!=n or mask&~15 or not mask&(1<<bsp):return None
    if mode=='native' and (n!=4 or bsp!=0 or mask!=15 or method!='monitor-c1'):return None
    if len(lines)!=n+1 or lines[-1]!='ap-owner: completed=yes retired=yes memory=retained policy_writes=0':return None
    rows=[];seen={bsp}
    for line in lines[1:-1]:
        m=re.fullmatch(r'ap-owner-cpu: id=([0-9]+) seen=([0-9]+) signature=([0-9]+) ready_us=([0-9]+) rounds=([0-9]+) max_us=([0-9]+) retire_us=([0-9]+) state=([0-9]+) fault=([0-9]+) waits=([0-9]+)',line)
        if not m:return None
        row=dict(zip(('id','seen','signature','ready_us','rounds','max_us','retire_us','state','fault','waits'),map(int,m.groups())))
        if row['id'] in seen or row['id']!=row['seen'] or not 0<=row['id']<4 or not mask&(1<<row['id']):return None
        if row['rounds']!=32 or row['state']!=2 or row['fault'] or any(row[k]>20000 for k in ('ready_us','max_us','retire_us')):return None
        if method=='monitor-c1' and not row['waits']:return None
        if mode=='native' and row['signature']!=native_signature:return None
        seen.add(row['id']);rows.append(row)
    if sum(1<<i for i in seen)!=mask:return None
    return {'status':'PASS','mode':mode,'cpus':n,'method':method,'rows':rows,'memory':'retained-until-reset','c3_requested':False}


def air71_timer_result(text, *, vm=False, single=False, cycles=False, allidle=False, depth=False, c7s=False, transfer=False):
    """Only accept a full ordered trace and matching processor retirement."""
    owner = ap_owner_result(text) if vm else air71_ap_result(text)
    mode = "vm" if vm else "native"
    if not owner or owner["mode"] != mode or owner["cpus"] != 4:
        return None
    lines = text.splitlines()
    steps = [line.split()[1:2] for line in lines if line.startswith("ap-step:")]
    levels = [line for line in lines if line.startswith("ap-depth:")]
    if c7s and not depth:
        return None
    if bool(levels) != depth or (depth and (vm or not allidle)):
        return None
    if sum((cycles, single, allidle)) > 1:
        return None
    extra = "61 62 63 64 " if cycles or allidle else "61 62 63 " if single else ""
    expected = "01 05 10 20 21 22 23 30 40 50 60 " + extra + "70 80 90"
    if transfer:
        checkpoint = "ap-step: 84 Display request transfer. Restart into Ubuntu if halted."
        if not c7s or lines.count(checkpoint) != 1:
            return None
        expected = expected.replace("80 90", "80 84 90")
    if steps != [[n] for n in expected.split()]:
        return None
    if [s for s in lines if s.startswith("ap-step: 90 ")] != ["ap-step: 90 PASS. Starting devices for USB save"]:
        return None
    records = [line for line in lines if line.startswith("ap-timer:")]
    if len(records) != 1:
        return None
    count = 65 if cycles or allidle else 34 if single else 33
    match = re.fullmatch(rf"ap-timer: v=1 mode={mode} period=([1-9][0-9]{{4,5}}) delivered={count} irqs={count} restored=1 pass=1", records[0])
    scale = 10 if vm else 1
    if not match or not 58000 * scale <= int(match[1]) <= 67000 * scale:
        return None
    result = dict(owner=owner, period=int(match[1]), deliveries=count, restored=True)
    wakes = [line for line in lines if line.startswith("ap-single:")]
    cycle_lines = [s for s in lines if s.startswith(("ap-cycles:", "ap-wait:", "ap-cycle:"))]
    idle_lines = [s for s in lines if s.startswith(("ap-rtc:", "ap-idle:"))]
    if allidle:
        data = _allidle(idle_lines, vm, depth, c7s)
        if wakes or cycle_lines or not data:
            return None
        if depth:
            data["phases"] = _depth_phases(data["rows"], levels, c7s)
            if not data["phases"]:
                return None
        result["allidle"] = data
        result["owner"]["c3_requested"] = not vm
        return result
    if idle_lines:
        return None
    if cycles:
        data = _cycles(cycle_lines, vm)
        if wakes or not data:
            return None
        result["cycles"] = data
        result["owner"]["c3_requested"] = not vm
        return result
    if cycle_lines:
        return None
    if not single:
        return None if wakes else result
    if len(wakes) != 1:
        return None
    kind = "vm-poll" if vm else "mwait-c3"
    wake = re.fullmatch(rf"ap-single: mode={kind} proof_us=([1-9][0-9]{{4}}) elapsed_us=([1-9][0-9]{{3,4}}) "
                        r"guard_us=([1-9][0-9]{4}) pending=1 backup=0 drained=1 done=1", wakes[0])
    if not wake:
        return None
    proof, elapsed, guard = map(int, wake.groups())
    if not (14500 <= proof <= 18000 and 9000 <= elapsed <= 11000 and 14500 <= guard <= 18000):
        return None
    result["wake"] = dict(mode=kind, proof_us=proof, elapsed_us=elapsed, guard_us=guard, backup=False)
    return result


def _cycles(lines, vm):
    """Accept zero residency, reject missing, reordered or impossible samples."""
    if len(lines) != 65:
        return None
    mode = "vm-poll" if vm else "mwait-c3"
    head = re.fullmatch(rf"ap-cycles: mode={mode} proof_us=([1-9][0-9]{{4}}) rounds=32 core=0 guard=2", lines[0])
    if not head or not 14500 <= int(head[1]) <= 18000:
        return None
    rows = []
    for n in range(1, 33):
        if lines[2*n-1] != f"ap-wait: round={n} of 32":
            return None
        paired = int(n > 16)
        m = re.fullmatch(rf"ap-cycle: n={n} sibling={paired} elapsed_us=([1-9][0-9]{{3,4}}) "
                         r"guard_us=([1-9][0-9]{4}) pending=1 backup=0 drained=1 done=1 peer_ok=1 "
                         r"tsc=(0|[1-9][0-9]{0,8}) c3=(0|[1-9][0-9]{0,8}) pass=1", lines[2*n])
        if not m:
            return None
        elapsed, guard, ticks, c3 = map(int, m.groups())
        if not (9000 <= elapsed <= 11000 and 14500 <= guard <= 18000):
            return None
        if vm:
            if ticks or c3:
                return None
        elif not (1450*elapsed <= ticks <= 1750*elapsed and c3 <= ticks):
            return None
        rows.append(dict(round=n, sibling_c3=bool(paired), elapsed_us=elapsed,
                         guard_us=guard, tsc=ticks, core_c3=c3))
    phases = {}
    for name, group in (("sibling_c1", rows[:16]), ("sibling_c3", rows[16:])):
        ticks = sum(r["tsc"] for r in group)
        c3 = sum(r["core_c3"] for r in group)
        times = [r["elapsed_us"] for r in group]
        phases[name] = dict(min_us=min(times), max_us=max(times), tsc=ticks, core_c3=c3,
                            percent=round(100*c3/ticks, 4) if ticks else None)
    return dict(mode=mode, proof_us=int(head[1]), phases=phases, rows=rows)


def _allidle(lines, vm, depth=False, c7s=False):
    """One sample per physical core. Package deltas share the BSP bracket."""
    mode = "vm-poll" if vm else "mwait-c3"
    if depth:
        mode = "mwait-c7s" if c7s else "mwait-depth"
    if len(lines) != 33:
        return None
    head = re.fullmatch(rf"ap-rtc: mode={mode} edges=3 gap=([1-9][0-9]{{5,6}}) post=([1-9][0-9]{{5,6}}) "
                        r"restored=1 rounds=32 fault=0", lines[0])
    if not head or any(not 990000 <= int(v) <= 1010000 for v in head.groups()):
        return None
    keys = ("tsc", "core0", "tsc2", "core2", "p2", "p3")
    counters = "".join(rf" {k}=(0|[1-9][0-9]{{0,7}})" for k in keys)
    rows = []
    for n, line in enumerate(lines[1:], 1):
        match = re.fullmatch(rf"ap-idle: n={n} age=(0|[1-9][0-9]{{0,5}}) us=([1-9][0-9]{{3,4}}) "
                             r"timer=1 backup=0 peers=1" + counters + r" pass=1", line)
        if not match:
            return None
        age, us, t, a, u, b, p2, p3 = map(int, match.groups())
        if age > 800000 or not 9000 <= us <= 11000 or (rows and age < rows[-1]["age"] + rows[-1]["us"]):
            return None
        if vm:
            if any((t, a, u, b, p2, p3)):
                return None
        elif not (1450*us <= t <= 1750*us and a <= t and t*9 <= u*10 <= t*11 and b <= u and p2+p3 <= t):
            return None
        rows.append(dict(round=n, age=age, us=us, tsc=t, core0=a, tsc2=u, core2=b, p2=p2, p3=p3))
    totals = {k: sum(r[k] for r in rows) for k in keys}
    percent = {}
    for key in ("core0", "core2", "p2", "p3"):
        denominator = totals["tsc2" if key == "core2" else "tsc"]
        percent[key] = round(100*totals[key]/denominator, 4) if denominator else None
    return dict(mode=mode, rtc_gap_us=int(head[1]), rtc_post_us=int(head[2]),
                totals=totals, percent=percent, rows=rows)


def _depth_phases(rows, levels, c7s=False):
    """Report observed counters independently of which hint was requested."""
    if len(levels) != 32:
        return None
    fields = ("c6_0", "c6_2", "p6", "p7")
    if c7s:
        fields += ("c7_0", "c7_2")
    pattern = "".join(rf" {k}=(0|[1-9][0-9]{{0,7}})" for k in fields)
    for row, line in zip(rows, levels):
        n = row["round"]
        hint = (0x32 if c7s else 0x20) if 9 <= n <= 24 else 0x10
        m = re.fullmatch(rf"ap-depth: n={n} hint={hint}" + pattern, line)
        if not m:
            return None
        values = dict(zip(fields, map(int, m.groups())))
        if (row["core0"] + values["c6_0"] + values.get("c7_0", 0) > row["tsc"] or
                row["core2"] + values["c6_2"] + values.get("c7_2", 0) > row["tsc2"] or
                row["p2"] + row["p3"] + values["p6"] + values["p7"] > row["tsc"]):
            return None
        row.update(values, hint=hint)
    phases = {}
    for name, group in (("before", rows[:8]), ("deeper", rows[8:24]), ("after", rows[24:])):
        keys = ("core0", "core2", "p2", "p3") + fields
        totals = {k: sum(r[k] for r in group) for k in ("tsc", "tsc2") + keys}
        percent = {k: round(totals[k]*100/totals["tsc2" if k in ("core2", "c6_2", "c7_2") else "tsc"], 4)
                   for k in keys}
        phases[name] = dict(hint=group[0]["hint"], rounds=len(group), totals=totals, percent=percent)
    return phases


def air71_rc6_result(text, *, temporary=False, cadence=False, depth=False, c7s=False, transfer=False):
    """Pair cold GT brackets with the CPU timeline relative to RTC edge two."""
    if depth and not (temporary and cadence):
        return None
    timer = air71_timer_result(text, allidle=True, depth=depth, c7s=c7s, transfer=transfer)
    lines = [s for s in text.splitlines() if s.startswith("ap-rc6:")]
    expected = ("ap-rc6: v=2 vcs1=10 borrowed=1 rounds=32" if temporary else
                "ap-rc6: v=1 vcs1=64 stores=0 bound=1 released=1 rounds=32")
    bursts = [s for s in text.splitlines() if s.startswith("ap-cadence:")]
    if cadence:
        if not temporary or len(bursts) != 32:
            return None
        expected = "ap-rc6: v=3 vcs1=10 borrowed=1 burst=8 rounds=32"
    elif bursts:
        return None
    if not timer or len(lines) != 33 or lines[0] != expected:
        return None
    us = r"(0|[1-9][0-9]{0,5})"
    word = r"(0|[1-9][0-9]{0,9})"
    total = span = 0
    previous = None
    for cpu, line in zip(timer["allidle"]["rows"], lines[1:]):
        m = re.fullmatch(rf"ap-rc6: n={cpu['round']} us={us},{us},{us},{us} "
                         rf"status={word},{word} ticks={word},{word}", line)
        if not m:
            return None
        a, b, c, d, s, t, start, end = map(int, m.groups())
        if not (a <= b <= cpu["age"] < cpu["age"] + cpu["us"] <= c <= d < 900000
                and max(b-a, d-c) <= 100 and d-a <= 15000 and max(s, t, start, end) < 0xffffffff):
            return None
        # The residency counter wraps at 32 bits. Reject implausible resets,
        # including between adjacent rounds, without adding gaps to the total.
        if previous and not cadence:
            before, after, last = previous
            if a < after or ((start-last) & 0xffffffff)*1280 > (b-before)*1000+1280:
                return None
        previous = c, d, end
        delta = (end-start) & 0xffffffff
        if not cadence and delta*1280 > (d-a)*1000+1280:
            return None
        cpu["rc6"] = dict(us=[a,b,c,d], status=[s,t], ticks=[start,end], delta_ticks=delta)
        total += delta
        span += d-a
    timer["rc6"] = dict(vcs1=10 if temporary else 64, stores=2 if temporary else 0, ticks=total, nominal_ns=total*1280,
                        outer_us=span, percent_of_outer=round(total * 128 / span, 4))
    if cadence:
        detail = _rc6_cadence(timer["allidle"]["rows"], bursts)
        if not detail:
            return None
        timer["rc6"]["cadence"] = detail
        if depth:
            rows = timer["allidle"]["rows"]
            start = 0
            for phase in timer["allidle"]["phases"].values():
                end = start + phase["rounds"]
                first, last = rows[start]["rc6"], rows[end-1]["rc6"]
                span = last["us"][3] + last["burst"][-1][0] - first["us"][0]
                ticks = (last["burst"][-1][1] - first["ticks"][0]) & 0xffffffff
                phase["rc6"] = dict(ticks=ticks, us=span, percent=round(ticks*128/span, 4))
                start = end
    return timer


def _rc6_cadence(rows, bursts):
    """Validate a continuous counter timeline, including gaps and eight post-wait reads."""
    first = rows[0]["rc6"]["us"][0]
    last_us, last_tick = first, rows[0]["rc6"]["ticks"][0]
    continuous = 0
    steps = []
    outliers = []
    for cpu, line in zip(rows, bursts):
        n = cpu["round"]
        m = re.fullmatch(rf"ap-cadence: n={n} tsc=([1-9][0-9]{{6,7}}) excess=([01])" +
                         r" (0|[1-9][0-9]{0,2}),(0|[1-9][0-9]{0,9})"*8, line)
        if not m:
            return None
        tsc, flag, *points = map(int, m.groups())
        rc = cpu["rc6"]
        a, _, _, d = rc["us"]
        start, end = rc["ticks"]
        if a < last_us or not 1450*(d-a) <= tsc <= 1750*(d-a) or tsc < cpu["tsc"]:
            return None
        gap = (start-last_tick) & 0xffffffff
        continuous += gap + rc["delta_ticks"]
        excess = rc["delta_ticks"]*1280 - (d-a)*1000
        if flag != int(excess > 1280):
            return None
        if flag:
            outliers.append(n)
        last_us, last_tick = d, end
        burst = []
        for offset, tick in zip(points[::2], points[1::2]):
            if tick >= 0xffffffff or offset > 100 or not last_us <= d+offset < 900000:
                return None
            step = (tick-last_tick) & 0xffffffff
            continuous += step
            steps.append(step)
            burst.append([offset, tick])
            last_us, last_tick = d+offset, tick
        rc.update(bracket_tsc=tsc, excess_ns=excess, gap_ticks=gap, burst=burst,
                  cumulative_ticks=continuous, cumulative_us=last_us-first)
    span = last_us-first
    if continuous*1280 > span*1000+1280:
        return None
    return dict(continuous_ticks=continuous, continuous_us=span,
                percent=round(continuous*128/span, 4), excess_rounds=outliers,
                unchanged_reads=steps.count(0), largest_step_ticks=max(steps))


def air71_latency_result(lines, rows):
    """Four boundary samples, outside both MWAIT and trailing GPU reads."""
    records = [line for line in lines if line.startswith("ap-latency:")]
    if (len(rows) != 32 or len(records) != 21 or
            records[0] != "ap-latency: v=1 points=4 fault=0"):
        return None
    points = []
    for index, n in enumerate((0, 8, 24, 32)):
        pos = 1 + index * 5
        point = _latency_point(records[pos:pos+5], n)
        if not point:
            return None
        start, end = point["us"]
        if n:
            prior = rows[n-1]["rc6"]
            if start < prior["us"][3] + prior["burst"][-1][0]:
                return None
        if n < 32 and end > rows[n]["rc6"]["us"][0]:
            return None
        points.append(point)
    return dict(points=points, outstanding_ltr="unknown")


def _latency_point(records, n, prefix="ap-latency:"):
    from hardware_platform import latency_decode
    from hardware_package import irtl_decode
    devices = (24, 216, 224, 225, 226, 228, 229, 512, 768, 1024, 1280,
               1536, 1560, 1568, 1576, 1584, 1792)
    limits = {512, 768, 1024, 1280, 1792}
    if len(records) != 5:
        return None
    match = re.fullmatch(rf"{prefix} after={n} us=([0-9]{{1,10}}),([0-9]{{1,10}}) irtl=([0-9]{{1,5}})", records[0])
    if not match:
        return None
    start, end, irtl = map(int, match.groups())
    if not (0 <= end-start <= 5000 and (prefix == "ap-post:" or end < 800000) and irtl_decode(irtl)):
        return None
    samples = []
    for j, line in enumerate(records[1:]):
        chunk = devices[j*5:j*5+5]
        fields = line.split()
        if len(fields) != len(chunk)+1 or fields[0] != prefix:
            return None
        for bdf, field in zip(chunk, fields[1:]):
            match = re.fullmatch(rf"{bdf},([0-9]{{1,3}}),([0-9]{{1,10}})", field)
            if not match:
                return None
            flags, raw = map(int, match.groups())
            link = bdf >= 224
            if flags > (511 if link else 63 if bdf == 24 else 31) or raw >= 2**32:
                return None
            sample = dict(bdf=bdf, power_state=flags & 3, bus_master=bool(flags & 4),
                          pme_enabled=bool(flags & 8), pme_status=bool(flags & 16),
                          pending=bool(flags & 32) if bdf != 216 else None,
                          aspm=(flags >> 6) & 3 if link else None,
                          ltr_enabled=bool(flags & 256) if link else None)
            if bdf in limits:
                snoop, other = latency_decode(raw & 65535), latency_decode(raw >> 16)
                if None in (snoop, other):
                    return None
                sample.update(max_snoop_ns=snoop, max_nosnoop_ns=other, raw=raw)
            elif raw:
                return None
            samples.append(sample)
    return dict(after=n, us=[start, end], irtl=irtl_decode(irtl), devices=samples)


def air71_wake_trace(lines):
    """Preserve refused-round evidence separately from acceptance."""
    def tagged(prefix):
        return [line for line in lines if line.startswith(prefix)]

    heads = tagged("ap-wake:")
    peers = tagged("ap-peer:")
    post = tagged("ap-post:")
    if len(heads) != 1:
        return None
    match = re.fullmatch(r"ap-wake: v=1 failed=([0-9]{1,2}) fault=([0-9]{1,2}) "
                         r"release=([0-9]{1,20}) safe=([01]) scanned=([01]) device=([0-9]{1,5})", heads[0])
    if not match:
        return None
    n, fault, release, safe, scanned, device = map(int, match.groups())
    if n > 32 or fault > 10 or release >= 2**64:
        return None
    if not n:
        return None if peers or post or safe or scanned or release or fault else dict(failed=0, device=device)
    rtc = tagged("ap-rtc:")
    idle = tagged("ap-idle:")
    # An RC6 read can fail before opening the CPU bracket.
    attempted = len(idle) == n
    if (len(peers) != 3 or len(rtc) != 1 or not rtc[0].endswith(f" fault={fault}") or
            " restored=1 " not in rtc[0] or len(idle) not in (n-1, n) or
            (not attempted and (release or fault)) or
            len(post) != 5*scanned or scanned and (not safe or device)):
        return None
    end_us = 0
    if idle:
        timing = re.match(rf"ap-idle: n={len(idle)} age=([0-9]{{1,6}}) us=([0-9]{{1,10}}) ", idle[-1])
        if not timing:
            return None
        end_us = sum(map(int, timing.groups()))
    result = dict(failed=n, attempted=attempted, fault=fault, release_tsc=release, peers=[], rollback_verified=bool(safe),
                  scan_fault=device, post=None, outstanding_ltr="unknown")
    ids = set()
    for line in peers:
        keys = "id armed done early ack cmd start end c3 c6 c7".split()
        match = re.fullmatch("ap-peer: " + " ".join(key + r"=([0-9]{1,20})" for key in keys), line)
        if not match:
            return None
        row = dict(zip(keys, map(int, match.groups())))
        cpu, armed, done, early, ack, cmd, start, end, c3, c6, c7 = row.values()
        if (max(row.values()) >= 2**64 or cpu not in (1, 2, 3) or cpu in ids or
                not n-1 <= done <= armed <= len(idle) or early not in (0, n) or
                ack not in (32 if n == 1 else 511+n, 512+n)):
            return None
        ids.add(cpu)
        if done == n:
            if (not 0 < start < end or c3+c6+c7 > end-start or
                    cmd not in (256+n, 512+n, 2**64-1) or early and cmd != 256+n):
                return None
            row.update(ticks=end-start, saw_arm=cmd == 256+n)
        elif early or cmd or start or end or c3 or c6 or c7 or ack == 512+n:
            return None
        result["peers"].append(row)
    if safe:
        rollback = "air71-vcs1: original=64 applied=10 persisted=10 restored=64 stores=2 leases=3 wake_writes=9 complete=0"
        if (set(tagged("air71-vcs1:")) != {rollback} or
                tagged("ap-owner: completed=") != ["ap-owner: completed=yes retired=yes memory=retained policy_writes=0"] or
                len(tagged("ap-timer:")) != 1 or not tagged("ap-timer:")[0].endswith(" restored=1 pass=0")):
            return None
    before = tagged("ap-latency:")
    boundaries = [i for i in (0, 8, 24) if i < n]
    if (len(before) != 1+5*len(boundaries) or
            before[0] != f"ap-latency: v=1 points={len(boundaries)} fault=0"):
        return None
    points = [_latency_point(before[1+i*5:6+i*5], b) for i, b in enumerate(boundaries)]
    if not all(points):
        return None
    result["before"] = points
    if scanned:
        point = _latency_point(post, n, "ap-post:")
        if not point or point["us"][0] < max(points[-1]["us"][1], end_us):
            return None
        result["post"] = point
        result["changed_bdfs"] = [x["bdf"] for x, y in zip(points[-1]["devices"], point["devices"]) if x != y]
    return result
