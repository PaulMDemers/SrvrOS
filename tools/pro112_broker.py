"""Validate the pre-init RAM lease independently of the later VM desktop."""
import argparse
import json
from pathlib import Path
import re


def verify_home(text, *, missing=False, vm=True, unified=False):
    """The pre-init lease must live entirely inside one workspace hold."""
    refused = "pro112-home: refused before display entry"
    begin = "pro112-home: v=1 mounted=1 held=1"
    launch = "pro112-home-apps: v=1 scale=2 workspace=1"
    end = "pro112-home-end: v=1 idle=1 synced=1 released=1"
    if vm and ("pro112-panel:" in text or "pro112-unified:" in text):
        raise ValueError("Native providers on VM")
    if missing:
        if (not vm or text.splitlines().count(refused) != 1 or
                "retina-trial: workspace unavailable; desktop skipped" not in text or
                any(key in text for key in (begin, launch, end, "workspace: ready", "deskd: ready",
                                             "deskd: gfx-present begin", "pro112-live-input:", "pro112-tree:"))):
            raise ValueError("Missing Home must refuse before display entry")
        return dict(vm=True, home=False, refused=True)
    if refused in text or any(text.splitlines().count(key) != 1 for key in (begin, launch, end)):
        raise ValueError("Missing or duplicate Home receipt")
    markers = ["workspace: ready at /work/srvros-work", begin, launch, "deskd: gfx-present begin"]
    if vm:
        markers.append("file-result role=text op=2 status=0")
    markers.extend(["pro112-desktop:", "pro112-tree:", "workspace: flushed", end, "init: started"])
    positions = [text.index(marker) for marker in markers]
    if positions != sorted(positions) or "workspace: unmounted" in text[:text.index(end)]:
        raise ValueError("Home lifetime order")
    proof = dict(verify(text, vm=vm, interactive=True), home=True, synced=True)
    if unified:
        panel, = (s for s in text.splitlines() if s.startswith("pro112-panel:"))
        providers, = (s for s in text.splitlines() if s.startswith("pro112-unified:"))
        p = re.fullmatch(r"pro112-panel: ready=1 initial=(\d+) final=(\d+) writes=(\d+) restored=1 retired=1", panel)
        k = re.fullmatch(r"pro112-unified: v=1 lowered=(\d+) raised=(\d+) muted=1 stopped=1", providers)
        if not p or not k or not text.index("pro112-tree:") < text.index(panel) < text.index(providers) < text.index(end):
            raise ValueError("Unified Home handback")
        initial, final, writes = map(int, p.groups())
        lowered, raised = map(int, k.groups())
        if not (0 < initial <= 1953 and 0 < final <= 1953 and (writes or initial == final)):
            raise ValueError("Invalid Pro11,2 panel duty")
        proof.update(panel_writes=writes, lowered=lowered, raised=raised, muted=True, stopped=True)
    return proof


def verify_forced(text, vm):
    """Require involuntary owner cleanup before init or any other desktop."""
    lines = text.splitlines()
    exit_line = 'run: pid=1 exited status=137'
    if lines.count(exit_line) != 1:
        raise ValueError('Missing SIGKILL status')
    first = lines[:lines.index(exit_line)]
    if (first.count('deskd: gfx-present begin') != 1 or first.count('deskd: ready; independent clients, sealed surfaces') != 1
            or any(s.startswith(('deskd: gfx-present end','deskd: exited','bg: entering pid=')) for s in first)):
        raise ValueError('Expected a childless client without cooperative END')
    proof = [s for s in lines if s.startswith(('pro112-forced:', 'pro112-broker:', 'pro112-broker-end:',
                                              'pro112-repeat:', 'pro112-live:', 'pro112-live-input:'))]
    if not vm:
        if proof[:2] != ['pro112-live-input: ready=1',
                         'pro112-live: submitted=90 checkpoints=180 returned=1 compared=1 retired=1 uncertain=0']:
            raise ValueError('Incomplete live handback')
        proof = proof[2:]
    if len(proof)!=4 or proof[1:] != [
            'pro112-forced: frame=90 signal=1 cleanup=1 automatic=1 idle=1',
            'pro112-repeat: frames=0',
            'pro112-broker-end: exited=0 status=137 clean=1 stale_denied=1 staging_free=1 freed=1 live='+str(int(not vm))]:
        raise ValueError('Missing forced retirement')
    m = re.fullmatch(r'pro112-broker: v=1 vm=(\d) prepared=1 excluded=1 pid=1 begins=1 '
                     r'damage=(\d+) frames=90 tiles=(\d+) audits=5 ends=1 fault=0', proof[0])
    if not m or int(m[1])!=int(vm) or not int(m[2]) or not 10350+88<=int(m[3])<=90*5175:
        raise ValueError('Incomplete forced frame sequence')
    return dict(vm=vm, pid=1, frames=90, tiles=int(m[3]), status=137, automatic=True, clean=True)


def verify_apps(text, vm, held_exit=False, interactive=False):
    lines = text.splitlines()
    def one(prefix, pattern):
        found = [s for s in lines if s.startswith(prefix)]
        m = re.fullmatch(prefix+pattern, found[0]) if len(found)==1 else None
        if not m:
            raise ValueError('Missing or invalid '+prefix)
        return tuple(map(int, m.groups()))

    peak, = one('pro112-tree:', r' peak=(\d+) remaining=0 retired=1')
    if interactive:
        text_pid, _, _ = one('pro112-desktop-ready:', r' text=(\d+) x=(-?\d+) y=(-?\d+)')
        frames, moves, reused, drops, switches, elapsed, reaped = one('pro112-desktop:',
            r' frames=(\d+) moves=(\d+) reused=(\d+) drops=(\d+) switches=(\d+) elapsed_us=(\d+) reaped=(\d+) errors=0 exit=1 clean=1')
        if (text_pid<2 or peak<2 or not reaped or not 2<=frames<=1000000000 or not elapsed
                or not reused<=moves<=frames or switches>frames
                or (vm and (not reused or not drops or not switches or reaped<2 or 'deskhelp: page=' not in text))):
            raise ValueError('Incomplete interactive session')
    else:
        help_pid, text_pid, _, _ = one('pro112-apps-ready:', r' help=(\d+) text=(\d+) x=(\d+) y=(\d+)')
        frames, moves, drops, switches, buttons, elapsed, reaped = one('pro112-apps:',
            r' frames=(\d+) moves=(\d+) drops=(\d+) switches=(\d+) buttons=([01]) elapsed_us=(\d+) reaped=(\d+) errors=0 clean=1')
        # The timed desktop can stop reading events before the trackpad releases.
        # Require the exact expected state. VM qualification always requires release.
        if buttons != int(held_exit) or (vm and buttons):
            raise ValueError('Unexpected application button state')
        limit, minimum, maximum = 900, 14500000, 18000000
        if 'gap112-' in text:
            profile = one('gap112-profile:', r' seconds=(\d+) limit=(\d+) unit_us=8')
            if profile == (20,1250):
                limit, minimum, maximum = 1250, 20000000, 23000000
            elif profile == (60,3700):
                limit, minimum, maximum = 3700, 60000000, 63000000
            else:
                raise ValueError('Unknown gap profile')
        if (min(help_pid,text_pid)<2 or help_pid==text_pid or peak<3 or reaped<2 or not 12<=frames<=limit
                or not minimum<=elapsed<=maximum or (vm and not (moves and drops and switches))):
            raise ValueError('Incomplete application session')
    one('pro112-broker-end:', ' exited=1 status=0 clean=1 stale_denied=1 staging_free=1 freed=1 live='+str(int(not vm)))
    repeats, = one('pro112-repeat:', r' frames=(\d+)')
    damage, tiles = one('pro112-broker:', f' v=1 vm={int(vm)} prepared=1 excluded=1 pid=1 begins=1 '
        rf'damage=(\d+) frames={frames} tiles=(\d+) audits={2+frames//30} ends=1 fault=0')
    if not damage or repeats>frames-2 or not 10350+frames-2-repeats<=tiles<=(frames-repeats)*5175:
        raise ValueError('Application damage accounting')
    if not vm:
        one('pro112-live-input:', ' ready=1')
        one('pro112-live:', f' submitted={frames} checkpoints={2*frames} returned=1 compared=1 retired=1 uncertain=0')
    markers = ['deskd: gfx-present begin','pro112-apps-ready:', 'pro112-apps:',
               'run: pid=1 exited status=0','pro112-tree:', 'pro112-broker:', 'pro112-broker-end:']
    if interactive:
        markers[1:3] = ['pro112-desktop-ready:', 'pro112-desktop:']
    positions = [text.index(marker) for marker in markers]
    if positions != sorted(positions):
        raise ValueError('Application teardown order')
    result = dict(vm=vm, frames=frames, pid=1, moves=moves, drops=drops, switches=switches,
                  elapsed_us=elapsed, peak=peak, reaped=reaped, tiles=tiles, clean=True)
    if interactive:
        result.update(interactive=True, reused=reused)
    elif not vm:  # Preserve the exact saved VM qualification schema.
        result['buttons'] = buttons
    return result


def verify(text, *, vm=False, queued=False, live=False, forced=False, apps=False, held_exit=False, interactive=False):
    if interactive:
        if apps or queued or live or forced or held_exit:
            raise ValueError('Conflicting interactive profile')
        return verify_apps(text, vm, interactive=True)
    if held_exit and not apps:
        raise ValueError('Held exit requires the applications profile')
    if apps:
        if queued or live or forced:
            raise ValueError("Conflicting presentation profiles")
        return verify_apps(text, vm, held_exit)
    if forced:
        if queued or live:
            raise ValueError("Conflicting presentation profiles")
        return verify_forced(text, vm)
    lines = text.splitlines()
    rows = [s for s in lines if s.startswith(('pro112-client:', 'pro112-drag:', 'pro112-broker:', 'pro112-broker-end:'))]
    moves, extra, repeats = 179, {}, 0
    if live:
        drag = re.fullmatch(r'pro112-drag: frames=180 moves=(\d+) releases=(\d+) reaped=1 errors=0',
                            rows[0]) if len(rows)==3 else None
        if not drag or queued:
            raise ValueError('Incomplete live client session')
        moves, releases = map(int,drag.groups())
        extra = dict(releases=releases, interactive=moves>=8 and releases>0)
        repeat = [s for s in lines if s.startswith('pro112-repeat:')]
        m = re.fullmatch(r'pro112-repeat: frames=(\d+)', repeat[0]) if len(repeat)==1 else None
        if not m or int(m[1])>178:
            raise ValueError('Invalid repeated frame count')
        repeats = extra['repeats'] = int(m[1])
        if vm and not extra['interactive']:
            raise ValueError('VM drag or release missing')
        if not vm:
            proof = [s for s in lines if s.startswith(('pro112-live:', 'pro112-live-input:'))]
            if proof != ['pro112-live-input: ready=1',
                         'pro112-live: submitted=180 checkpoints=360 returned=1 compared=1 retired=1 uncertain=0']:
                raise ValueError('Live broker handback missing')
    elif len(rows) != 3 or rows[0] != 'pro112-client: frames=180 moves=179 reaped=1 errors=0':
        raise ValueError('Incomplete or ambiguous RAM client session')
    match = re.fullmatch(r'pro112-broker: v=1 vm=(\d) prepared=1 excluded=1 pid=([1-9]\d*) begins=1 '
                         r'damage=(\d+) frames=180 tiles=(\d+) audits=8 ends=1 fault=0', rows[1])
    if not match:
        raise ValueError('Missing ownership or frame proof')
    guest, pid, damage, tiles = map(int, match.groups())
    if guest != int(vm) or not damage or not 2*5175+178-repeats <= tiles <= (180-repeats)*5175:
        raise ValueError('Unexpected environment or damage accounting')
    suffix = f'live={int(not vm)}' if live else 'gpu_writes=0'
    if rows[2] != ('pro112-broker-end: exited=1 status=0 clean=1 stale_denied=1 '
                   f'staging_free=1 freed=1 {suffix}'):
        raise ValueError('RAM broker did not retire cleanly')
    if queued:
        proof = [s for s in lines if s.startswith('pro112-queue:')]
        clean = [s for s in lines if s.startswith('pro112-queue-end:')]
        m = re.fullmatch(r'pro112-queue: ready=1 unique=(\d+) replay=300 native=' + str(int(not vm)),
                         proof[0]) if len(proof)==1 else None
        if not m or not 1 <= int(m[1]) <= 98304 or not lines.index(rows[0]) < lines.index(proof[0]) < lines.index(rows[1]):
            raise ValueError('Incomplete queue or unsafe handoff')
        if vm and clean != ['pro112-queue-end: freed=1']:
            raise ValueError('Missing VM queue cleanup')
        extra = dict(unique=int(m[1]), replay=300)
    return dict(**extra, vm=vm, pid=pid, damage=damage, tiles=tiles, frames=180, moves=moves,
                reaped=1, audits=8, staging_pages=5063, pair_pages=10350, clean=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    boot, final = [(args.session/name).read_text() for name in ('boot.log','exit.log')]
    result = verify(boot)
    if result != verify(final) or 'retina-trial: desktop returned=0' not in final.splitlines():
        raise ValueError('Mismatched native snapshots or unexpected interactive desktop')
    print(json.dumps(result, indent=2))
