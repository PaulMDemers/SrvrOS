"""Offline only. Hold peer order fixed through the first changed decision."""
import json
from pathlib import Path
import sys

import pro121_handoff
import pro121_order
import pro121_startup


def simulate(gate, handoff, order):
    entry = gate['edges'][0]
    spans = [t for t in order['transfers'] if t['first_workspace'] and
             t['incoming'] and t['spans_copy'] and t['actor'] == 'initial_owner'
             and t['depth'] == entry['depth'] and t['syscall'] == entry['owner_syscall']]
    if (gate['initial_owner'] != 'initial_owner' or len(spans) != 1 or
            spans[0]['end_us'] > gate['entry_to_release_us']):
        raise ValueError('missing contended workspace read through first copy')
    release = next(e for e in gate['edges'] if e['event'] == 'release' and not e['depth'])
    acquire = next((e for e in gate['edges'] if e['event'] == 'acquire'
                    and e['tsc'] > release['tsc']), None)
    if not acquire or handoff['wake']['tsc'] >= acquire['tsc']:
        raise ValueError('missing first free interval')
    gap = acquire['offset_us'] - release['offset_us']
    result = dict(depth=entry['depth'], read_bytes=spans[0]['bytes'],
                  observed_selection_us=gate['release_to_desktop_selection_us'],
                  observed_first_acquisition_us=gap,
                  observed_reacquisitions=gate['reacquisitions_before_selection'],
                  decisions=[], changed_at_us=None)
    # Model scheduler_io_wait before any blit setup. Only the final unwind
    # wakes the waiter. The wake snapshot itself cannot grant a turn.
    if handoff['wake']['desktop_registered']:
        raise ValueError('desktop already registered')
    for call in handoff['calls']:
        if call['tsc'] >= acquire['tsc']:
            break
        if (call['desktop_registered'] or call['actor'] == 'desktop' or call['depth']
                or call['after_release_us'] + call['scan_us'] >= gap):
            raise ValueError('inconsistent free interval')
        target = call['target']
        if call['eligible'] and not call['peers_ahead']:
            target = 'desktop'
        result['decisions'].append(dict(at_us=call['after_release_us'],
                                        syscall=call['syscall'], caller=call['actor'],
                                        ahead=call['peers_ahead'], observed=call['target'],
                                        simulated=target))
        if target != call['target']:
            result['changed_at_us'] = call['after_release_us']
            break  # A different dispatch invalidates the remaining observations.
    return result


def replay(text):
    return simulate(pro121_startup.replay(text), pro121_handoff.replay(text),
                    pro121_order.replay(text))


if __name__ == '__main__':
    print(json.dumps(replay(Path(sys.argv[1]).read_text()), indent=2))
