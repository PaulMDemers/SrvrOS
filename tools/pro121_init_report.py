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


def replay(session, logs, release):
    stages = mappings(session, logs, release, first='init')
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
    if any(line.startswith(('pro121-', 'bcm43602-')) and not line.startswith('pro121-efi-return: ')
           for line in logs['exit.log'][len(logs['boot.log']):].decode().splitlines()):
        raise ValueError('late diagnostic evidence')
    for marker, count in [('list_running=1 receive_running=1 issued_or_active=0', 2),
                          ('translation=0 root_present=1', 2),
                          ('observed=1 fenced=1 domain_verified=0 live_allowed=0', 1)]:
        if text.count(marker) != count:
            raise ValueError('missing DMA guard')
    return dict(stages=stages, **survey(text))
