"""Check post-wake snapshots and the real startup handoff decisions."""
from pro121_callers import rows
from pro121_startup import replay as startup_replay
from pro121_tick import decode

ROLES = ('none', 'desktop', 'original_owner', 'other')


def replay(text):
    startup = startup_replay(text)
    edges = startup['edges']
    release = next(e['tsc'] for e in edges if e['event']=='release' and not e['depth'])
    selection = next(e['tsc'] for e in edges if e['event']=='select' and
                     e['actor']=='desktop' and e['tsc']>release)
    return analyze(text, release, selection, decode(text)['tsc']['mhz'])


def analyze(text, release, selection, mhz):
    raw = list(rows(text, 'pro121-turn:', 13))
    if (not 1 <= len(raw) <= 64 or list(rows(text, 'pro121-handoffs:', 4)) != [[1, len(raw), 0, 0]]):
        raise ValueError('incomplete startup handoff trace')
    previous = release
    events = []
    for i, row in enumerate(raw):
        (index, stamp, cycles, actor, syscall, depth, eligible, pending, ready,
         ahead, desktop_ready, registered, target) = row
        if (index != i or max(row) >= 2**64 or not previous < stamp < stamp+cycles < selection
                or not 1 <= actor <= 3 or target > 3 or max(eligible, desktop_ready, registered)>1
                or not ahead <= ready <= pending or (eligible and depth)
                or (not i and (eligible or depth)) or (actor==1 and desktop_ready)):
            raise ValueError('invalid handoff snapshot')
        if bool(target) != bool(eligible and (ready or (registered and desktop_ready))):
            raise ValueError('handoff target missing or unexpected')
        if (target==1) != bool(eligible and desktop_ready and registered and not ahead):
            raise ValueError('desktop selection disagrees with cursor')
        previous = stamp+cycles
        events.append(dict(tsc=stamp, after_release_us=(stamp-release)/mhz, scan_us=cycles/mhz,
                           actor=ROLES[actor], syscall=syscall, depth=depth, eligible=bool(eligible),
                           pending_peers=pending, ready_peers=ready, peers_ahead=ahead,
                           desktop_ready=bool(desktop_ready), desktop_registered=bool(registered),
                           target=ROLES[target]))
    opportunities = [e for e in events[1:] if e['eligible'] and e['actor']!='desktop']
    # Rank is local to an observed snapshot. An earlier dispatch would change
    # all subsequent queue states. Do not replay these as a predicted wait.
    first = next((e for e in opportunities if not e['peers_ahead']), None)
    return dict(wake=events[0], calls=events[1:], opportunities=len(opportunities),
                actual_handoffs=sum(e['target']!='none' for e in events),
                first_clear_rotation_us=first['after_release_us'] if first else None,
                total_scan_us=sum(e['scan_us'] for e in events))
