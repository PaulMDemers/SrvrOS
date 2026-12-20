"""Pro wake observer fault injection and synthetic ownership only. No device I/O."""
from dataclasses import dataclass
import subprocess
import sys

from intel_display_capture import pro121_controls


@dataclass(frozen=True)
class Claim:
    owner: object
    epoch: int
    step: int = 0
    # Continuous external assurances. No native producer exists.
    firmware: bool = False
    peer_isolation: bool = False
    peer_drain: bool = False
    audio: bool = False
    submission: bool = False
    backing: bool = False


STAGES=('entry','prepare','first','first_ack','second','second_ack','verify','return')


def simulate(observation, original, proofs):
    """Consume ordered synthetic proofs. Only count modeled pulses, never issue I/O."""
    if not observation['quiescent'] or original.owner is None or original.step:
        return 'refused', 0
    pulses=0
    for i,stage in enumerate(STAGES,1):
        proof=next(proofs,None)
        expected=Claim(original.owner,original.epoch+int(i>=3),i,
                       firmware=True,peer_isolation=True,peer_drain=True,
                       audio=True,submission=True,backing=True)
        if proof!=expected:
            # After modeled preparation, never release through a lost owner.
            return ('refused' if i<=2 else 'retained'),pulses
        if stage in ('first','second'):
            pulses+=1
    return 'verified',pulses


def test_ownership(quiet,enabled):
    from dataclasses import replace
    old=Claim(object(),0)
    held=Claim(old.owner,0,firmware=True,peer_isolation=True,peer_drain=True,
               audio=True,submission=True,backing=True)
    path=[replace(held,step=i+1,epoch=int(i>=2)) for i in range(len(STAGES))]
    assert simulate(quiet,old,iter([replace(old,step=1)]))==('refused',0)
    assert simulate(enabled,old,iter(path))==('refused',0)
    assert simulate(quiet,old,iter(path))==('verified',2)
    for i,proof in enumerate(path):
        expected=('refused' if i<2 else 'retained',(0,0,0,1,1,2,2,2)[i])
        # Missing acknowledgement cannot be treated as success or retried.
        assert simulate(quiet,old,iter(path[:i]))==expected
        for change in [dict(owner=object()),dict(epoch=1-proof.epoch),dict(step=i)]+[
                {key:False} for key in ('firmware','peer_isolation','peer_drain','audio','submission','backing')]:
            broken=path.copy()
            broken[i]=replace(proof,**change)
            assert simulate(quiet,old,iter(broken))==expected


def main(binary):
    def run(mode,point=0):
        return subprocess.check_output([binary,mode,str(point)],text=True,timeout=10)
    def parse(text,enabled=False):
        empty=dict(tail=0,head=0,start=0,ctl=0,lo=1,hi=0)
        sample=dict.fromkeys(('rcs0','vcs0','vecs0','vcs1','bcs0'),empty)
        if enabled:
            sample['bcs0']=dict(empty,start=0x03eef000,ctl=0xf001)
        return pro121_controls(text,dict(elapsed_us=1000,samples=[sample,sample],
            enabled=16 if enabled else 0,pending=0),dict(parser_idle=3,flip_wait=0,tlb_pending=0),
            dict(audit=[dict(end_us=20)],quiet=[dict(start_us=100)]))
    def reject(text):
        try:
            parse(text)
        except ValueError:
            return
        raise AssertionError(text)
    normal=run('normal')
    quiet=parse(normal)
    enabled=parse(run('enabled'),True)
    assert quiet['quiescent'] and not enabled['quiescent']
    for obs in (quiet,enabled):
        assert not any(obs[k] for k in ('reset_allowed','retirement_allowed','mapping_allowed'))
    for mode in ('alias','address','ring','float-word','epoch','drift'):
        for point in range(12):
            reject(run(mode,point))
    for mode in ('stale','expired','old-census','unbatched','queue-change'):
        reject(run(mode))
    for mode in ('busy','reserved'):
        for point in range(6):
            assert not parse(run(mode,point))['quiescent']
    for old,new in [('grant=0','grant=1'),('writes=0','writes=1'),('returned=1','returned=0'),
                    ('quiet=1','quiet=0'),('geometry=31','geometry=15'),('pass=0','pass=1'),
                    ('gdrst=0','gdrst=1'),('count=6','count=5'),('end=','end=999999'),('begin=','begin=1 end_invalid=')]:
        assert old in normal
        reject(normal.replace(old,new,1))
    reject(normal+normal)
    import re
    reject(re.sub(r'begin=\d+', 'begin=19', normal))
    reject(re.sub(r'end=\d+', 'end=101', normal))
    test_ownership(quiet,enabled)
    print('Pro controls PASS: 91 adapter cases, 13 corrupt receipts, 80 ownership faults, no grants')


if __name__=='__main__':
    main(sys.argv[1])
