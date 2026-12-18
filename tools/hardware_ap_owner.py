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


def air71_timer_result(text, *, vm=False, single=False):
    """Only accept a full ordered trace and matching processor retirement."""
    owner = ap_owner_result(text) if vm else air71_ap_result(text)
    mode = "vm" if vm else "native"
    if not owner or owner["mode"] != mode or owner["cpus"] != 4:
        return None
    lines = text.splitlines()
    steps = [line.split()[1:2] for line in lines if line.startswith("ap-step:")]
    expected = "01 05 10 20 21 22 23 30 40 50 60 " + ("61 62 63 " if single else "") + "70 80 90"
    if steps != [[n] for n in expected.split()]:
        return None
    if [s for s in lines if s.startswith("ap-step: 90 ")] != ["ap-step: 90 PASS. Starting devices for USB save"]:
        return None
    records = [line for line in lines if line.startswith("ap-timer:")]
    if len(records) != 1:
        return None
    count = 34 if single else 33
    match = re.fullmatch(rf"ap-timer: v=1 mode={mode} period=([1-9][0-9]{{4,5}}) delivered={count} irqs={count} restored=1 pass=1", records[0])
    scale = 10 if vm else 1
    if not match or not 58000 * scale <= int(match[1]) <= 67000 * scale:
        return None
    result = dict(owner=owner, period=int(match[1]), deliveries=count, restored=True)
    wakes = [line for line in lines if line.startswith("ap-single:")]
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
