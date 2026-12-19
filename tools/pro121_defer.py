"""Validate first desktop blit ownership against the combined exit receipt."""
from pro121_paired import table
from pro121_tick import decode
from pro121_startup import replay as startup
from pro121_handoff import replay as handoff


def replay(text):
    gate = startup(text)
    turns = handoff(text)
    return check(gate, turns['wake'], table(text, 'defer', 5),
                 table(text, 'frame', 13)[0], decode(text)['tsc']['mhz'])


def check(gate, wake, records, frame, mhz):
    edges = gate['edges']
    busy = gate['initial_owner'] == 'initial_owner'
    if (gate['initial_owner'] == 'desktop' or len(records) != 1 or
            records[0][:3] != [1, 1, int(busy)] or records[0][4]):
        raise ValueError('unexpected first blit claimant, owner or admission')
    admitted = records[0][3]
    index, start, end, held, depth, owner, call, points = frame[:8]
    if (index or (held, depth, owner, call) != (1, 1, 0, 0) or not points or start >= end):
        raise ValueError('missing fresh graphics window')
    def stamp(kind, actor, depth):
        return next((e['tsc'] for e in edges if e['event'] == kind and
                     e['actor'] == actor and e['depth'] == depth), 0)
    acquired = stamp('acquire', 'desktop', 1)
    released = stamp('release', 'desktop', 0)
    returned = stamp('return', 'desktop', 0)
    if not edges[0]['tsc'] < acquired < start < end < released < returned:
        raise ValueError('copy outside owned interval')
    result = dict(deferred=busy, depth=edges[0]['depth'], checkpoints=points,
                  copy_us=(end-start)/mhz)
    if busy:
        unlocked = stamp('release', 'initial_owner', 0)
        selected = stamp('select', 'desktop', 0)
        if (not wake['desktop_registered'] or not wake['desktop_ready'] or
                not edges[0]['tsc'] < unlocked < wake['tsc'] < selected < admitted < acquired):
            raise ValueError('missing registered wake or unlocked admission')
        result.update(entry_to_admission_us=(admitted-edges[0]['tsc'])/mhz,
                      release_to_selection_us=(selected-unlocked)/mhz)
    elif admitted:
        raise ValueError('spurious deferral on free gate')
    return result
