"""Verify the opt-in five-point Pro EFI observation without granting ownership."""
import re

import intel_display_capture as display
from pro121_exclusion import routes
from pro121_mapping_report import replay as mappings


def survey(text):
    wake = display.pro121_wake(text)
    completion = display.pro121_retirement(text, wake)
    timeline = display.pro121_timeline(text, wake, completion)
    guards = display.pro121_guards(text, wake, timeline)
    bcs = display.pro121_blitter(text, wake, guards, timeline)
    routing = routes(text, wake, bcs)
    policy = display.pro121_initialization(text, wake, completion, bcs, require_port=True)
    if policy['state'] == 'blocked' or bcs['changes']:
        raise ValueError('initialization refused or queue changed')
    return dict(wake=wake, initialization=policy, blitter=bcs, routing=routing)


def replay(session, logs, release, *, stream=False, compare=False, linear=False):
    if sum((stream, compare, linear)) > 1:
        raise ValueError('select one observation profile')
    profile = 'linear' if linear else 'compare' if compare else 'stream' if stream else 'init'
    stages = mappings(session, logs, release, first=profile)
    stream = stream or compare or linear
    text = logs['boot.log'].decode()
    rows = [line for line in text.splitlines() if line.startswith('pro121-first:')]
    if len(rows) != 2:
        raise ValueError('expected a bounded EFI survey')
    start = re.fullmatch(r'pro121-first: start=(\d+) imported=(\d+)', rows[0])
    end = re.fullmatch(r'pro121-first: end=(\d+) same_table=1 bound=1', rows[1])
    observed = re.search(r'^pro121-map: loaded=\d+ prepared=\d+ observed=(\d+) ', text, re.M)
    if (not start or not end or not observed or
            not int(start[1]) < int(observed[1]) < int(start[2]) < int(end[1]) < 2**64 or
            not re.search(rf'^pro121-efi-boot: start={start[1]} ', text, re.M) or
            not text.index(rows[0]) < text.index('pro121-wake: phase=') < text.index('pro121-init: state=') < text.index(rows[1])):
        raise ValueError('missing EFI or wake binding')
    comparisons = [line for line in text.splitlines() if line.startswith('pro121-compare:')]
    linear_rows = [line for line in text.splitlines() if line.startswith('pro121-linear:')]
    if len(comparisons) != int(compare) or len(linear_rows) != int(linear):
        raise ValueError('unexpected classifier evidence count')
    if stream:
        stamps = [line for line in text.splitlines() if line.startswith('pro121-clock:')]
        timing = re.fullmatch(r'pro121-clock: point0_done=(\d+) released=(\d+)', stamps[0]) if len(stamps) == 1 else None
        if not timing or not int(start[2]) < int(timing[1]) < int(timing[2]) < int(end[1]):
            raise ValueError('missing or unordered blitter timestamps')
        expected = [f'pro121-page: sample={n} valid=11 drift=0 bme=1 pending=0 asls=1 swsci=1'
                    for n in range(4)]
        if linear:
            match = re.fullmatch(r'pro121-linear: begin=(\d+) end=(\d+) checked=(\d+) '
                                 r'linear=1 unchanged=1 accepted=1', linear_rows[0])
            if not match:
                raise ValueError('linear classification or equality check refused')
            begin, linear_end, finish = map(int, match.groups())
            if not int(start[2]) < begin < linear_end < finish < int(timing[1]):
                raise ValueError('invalid linear timestamps')
            expected.append(linear_rows[0])
        if compare:
            match = re.fullmatch(r'pro121-compare: begin=(\d+) linear_end=(\d+) grouped_start=(\d+) end=(\d+) '
                                 r'linear=1 unchanged=1 grouped=1 accepted=1', comparisons[0])
            if not match:
                raise ValueError('classifier disagreement or invalid baseline')
            begin, linear_end, grouped_start, finish = map(int, match.groups())
            if not int(start[2]) < begin < linear_end < grouped_start < finish < int(timing[1]):
                raise ValueError('invalid classifier timestamps')
            expected.append(comparisons[0])
        expected.append('pro121-stream: layout=2 watched=4 entries=1048576 matches=3 ring=16 '
                        'shared=49154 guard=1 private_frames=0 writes=0 grant=0')
        evidence = [line for line in text.splitlines() if line.startswith(
            ('pro121-stream:', 'pro121-compare:', 'pro121-linear:', 'pro121-page:', 'pro121-private:', 'pro121-pair:'))]
        if (evidence != expected or
                not text.index(rows[0]) < text.index(expected[0]) < text.index(expected[-1]) < text.index(stamps[0]) < text.index('pro121-wake: phase=')):
            raise ValueError('invalid streamlined mapping or requester evidence')
    elif 'pro121-stream:' in text:
        raise ValueError('unexpected streamlined evidence')
    if any(line.startswith(('pro121-', 'bcm43602-')) and not line.startswith('pro121-efi-return: ')
           for line in logs['exit.log'][len(logs['boot.log']):].decode().splitlines()):
        raise ValueError('late diagnostic evidence')
    for marker, count in [('list_running=1 receive_running=1 issued_or_active=0', 2),
                          ('translation=0 root_present=1', 2),
                          ('observed=1 fenced=1 domain_verified=0 live_allowed=0', 1)]:
        if text.count(marker) != count:
            raise ValueError('missing DMA guard')
    result = dict(stages=stages, **survey(text))
    if stream:
        result['ticks'] = dict(efi=int(start[1]), imported=int(start[2]), point0_done=int(timing[1]),
                               released=int(timing[2]), end=int(end[1]))
    if linear:
        result['classifier_ticks'] = dict(begin=begin, linear=linear_end-begin,
                                          recheck=finish-linear_end, end=finish)
    if compare:
        result['classifier_ticks'] = dict(begin=begin, linear=linear_end-begin,
                                          recheck=grouped_start-linear_end, grouped=finish-grouped_start,
                                          end=finish)
    return result
