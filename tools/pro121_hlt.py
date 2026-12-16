"""Read CPU0 HLT counts in an operator-selected quiet window of a verified Pro12,1 exit log."""
import argparse
import json
from pathlib import Path

from cpu_capture_format import expand_capture
from hardware_cpu_load import (decode_idle_prerequisites, phase_idle, phase_idle_entry,
                               phase_power)
from pro121_residency import require


def audit(text, start, end):
    require(0 <= start < end, 'invalid time window')
    require(not any(line.startswith(('cpu-mwait', 'cpu-load:', 'pro121-hlt: started=0'))
                    for line in text.splitlines()), 'unexpected experiment or refused capture')
    text = expand_capture(text)
    idle = phase_idle(text, start, end)
    require(idle and idle['supported'] == 127, 'missing Broadwell residency coverage')
    entry = phase_idle_entry(text, start, end)
    require(entry, 'invalid HLT capture')
    config = decode_idle_prerequisites(text, entry)
    require(config, 'missing or mismatched CPU0 configuration')
    # Restrict energy to the same deferred samples. Desktop checkpoints have
    # independent timestamps and could extend the interval beyond HLT coverage.
    retained = '\n'.join(line for line in text.splitlines() if line.startswith('cpu-load-power:'))
    power = phase_power(retained, start, end)
    require(power and all(power[k] == idle[k] for k in ('start_us', 'end_us', 'checkpoints')),
            'power coverage mismatch')
    return dict(hlt=entry, prerequisites=config, residency=idle, power=power)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exit_log', type=Path)
    parser.add_argument('start_us', type=int)
    parser.add_argument('end_us', type=int)
    args = parser.parse_args()
    try:
        print(json.dumps(audit(args.exit_log.read_text(errors='replace'),
                               args.start_us, args.end_us), indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
