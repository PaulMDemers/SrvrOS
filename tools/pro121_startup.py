"""Replay the diagnostic startup gate trace without predicting wait latency."""
from pro121_callers import rows
from pro121_tick import decode

ENTRY, RETURN, ACQUIRE, RELEASE, SELECT = range(1, 6)
KINDS = ('', 'entry', 'return', 'acquire', 'release', 'select')
ROLES = ('free', 'desktop', 'initial_owner', 'other')


def replay(text):
    rate = decode(text)['tsc']
    anchors = list(rows(text, 'pro121-ref:', 4))
    events = list(rows(text, 'pro121-gate:', 7))
    if not events or events[0][1] <= anchors[0][3] or events[-1][1] >= anchors[-1][1]:
        raise ValueError('startup outside calibration')
    return analyze(text, rate)


def analyze(text, rate):
    headers = list(rows(text, 'pro121-startup:', 6))
    raw = list(rows(text, 'pro121-gate:', 7))
    if len(headers) != 1 or not 1 <= len(raw) <= 64 or headers[0][:3] != [2, len(raw), 0]:
        raise ValueError('missing, invalid or truncated startup capture')
    later, ended = headers[0][4:]
    if not 0 <= later-ended <= 1 or later >= 2**64:
        raise ValueError('inconsistent later scopes')
    origin = raw[0][1]
    previous = 0
    initial = raw[0][4]
    depth = owner = releases = 0
    returned = selected = released = None
    edges = []
    for i, (index, stamp, kind, actor, after, level, syscall) in enumerate(raw):
        if (i != index or not previous < stamp < 2**64 or not 1 <= actor <= 3
                or after > 3 or bool(level) != bool(after) or (not after and syscall)
                or (initial != 2 and 2 in (actor, after)) or level >= 2**64 or syscall >= 2**64):
            raise ValueError('invalid startup event')
        if releases >= 4 and returned is not None:
            if i != len(raw)-1 or kind != SELECT or actor != 1 or selected or depth:
                raise ValueError('unexpected event after detailed capture')
            if bool(level) != bool(later-ended) or after == 1:
                raise ValueError('inconsistent ownership at selection')
            owner, depth = after, level
        elif selected is not None and releases >= 4:
            raise ValueError('late event')
        if i == 0:
            if kind != ENTRY or actor != 1 or initial > 2:
                raise ValueError('invalid first blit')
            depth, owner = level, initial
        elif kind == ACQUIRE:
            if depth and owner != actor:
                raise ValueError('foreign acquisition')
            owner = actor
            depth += 1
        elif kind == RELEASE:
            if not depth or owner != actor:
                raise ValueError('foreign release')
            depth -= 1
            if not depth:
                owner = 0
                releases += 1
                if released is None:
                    released = stamp
        elif kind == RETURN and actor == 1 and returned is None:
            returned = stamp
        elif kind == SELECT and actor in (1, 2):
            if actor == 1 and released and selected is None:
                selected = stamp
        else:
            raise ValueError('unexpected startup event')
        if (after, level) != (owner, depth):
            raise ValueError('missing ownership transition')
        edges.append(dict(event=KINDS[kind], actor=ROLES[actor], owner=ROLES[after],
                          depth=level, owner_syscall=syscall, tsc=stamp,
                          offset_us=(stamp-origin)/rate['mhz']))
        previous = stamp
    if releases != headers[0][3] or releases < 4 or returned is None or selected is None:
        raise ValueError('incomplete release or desktop selection evidence')
    if later and raw[-1][2:4] != [SELECT, 1]:
        raise ValueError('unexpected later scopes')
    result = dict(later_acquisitions=later, later_releases=ended, initial_owner=ROLES[initial], blit_syscall_us=(returned-origin)/rate['mhz'],
                  outer_releases=releases, edges=edges)
    if initial == 2:
        result.update(entry_to_release_us=(released-origin)/rate['mhz'],
                      return_to_release_us=(released-returned)/rate['mhz'],
                      release_to_desktop_selection_us=(selected-released)/rate['mhz'],
                      reacquisitions_before_selection=later+sum(e['event']=='acquire' and e['depth']==1
                                                          and released < e['tsc'] < selected for e in edges))
    return result
