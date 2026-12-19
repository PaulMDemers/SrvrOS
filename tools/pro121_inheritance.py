"""Compare verified Pro12,1 boot logs without reading hardware."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from intel_display_capture import pro121_session


def ring_range(queue, psr):
    """Intel BDW PRM 2c pp. 1345–1347, 1352. All ranges are half-open."""
    start, ctl = queue['start'], queue['ctl']
    if not ctl & 1:
        return None  # Disabled says nothing about ownership or residual readers.
    first = start >> 12
    end = first + 1 + ((ctl >> 12) & 0x1ff)
    if start & 4095 or end > (1 << 17):
        raise ValueError('invalid enabled BCS graphics range')
    def overlap(bounds):
        lo, hi = bounds
        return max(0, min(end, hi) - max(first, lo))
    return dict(ggtt_pages=[first, end], run_overlap=overlap(psr['run_gpu_pages']),
                span_overlap=overlap(psr['span_gpu_pages']))


def inherited_fields(report):
    # Keep the dynamic display counters and sample times out of the
    # configuration comparison. Never use this summary as an ownership gate.
    fields = {k: report[k] for k in ('inherited_layout', 'fence_observation',
              'psr_observation', 'page_observation', 'classification',
              'shared_page', 'gt_observation')}
    for name, rows in report['rows'].items():
        omit = {'sample': ('begin_us', 'end_us'), 'pipe': ('frames', 'line')}.get(name, ())
        fields[name] = [{k: v for k, v in row.items() if k not in omit} for row in rows]
    fields['backing'] = [{k: v for k, v in row.items() if k != 'duration_us'}
                         for row in report['backing_observation']['samples']]
    return fields


def observe(path):
    data = path.read_bytes()
    text = data.decode(errors='replace')
    sessions = re.findall(r'^workspace-log: directory=/work/srvros-work/Logs/(session-[0-9a-f]+-\d+) ', text, re.M)
    if len(sessions) != 1 or re.findall(r'^workspace-log: snapshot=(\S+)', text, re.M) != ['boot.log']:
        raise ValueError(f'{path}: expected one original boot snapshot')
    releases = re.findall(r'^cmdline: .*?srvros.desktop-release=([a-f0-9]{16})(?= |$)', text, re.M)
    if len(releases) != 1:
        raise ValueError(f'{path}: missing unique release')
    report = pro121_session(text, releases[0], require_wake=True)
    wake = report['wake']
    if not wake['stable'] or not wake['released']:
        raise ValueError(f'{path}: incomplete or unstable queue census')
    bcs = wake['samples'][0]['bcs0']
    sequence = report.get('blitter_sequence')
    return dict(session=sessions[0], sha256=hashlib.sha256(data).hexdigest(), release=releases[0],
                pre_wake=inherited_fields(report), queues=wake['samples'][0],
                wake_thread=wake['thread'], ring=ring_range(bcs, report['psr_observation']),
                earliest_bcs='verified_wake' if sequence else 'census',
                sequence=sequence)


def compare(observations):
    if len(observations) < 2 or len({r['session'] for r in observations}) != len(observations):
        raise ValueError('provide one distinct boot.log per boot')
    base = observations[0]
    def changed(key):
        names = set().union(*(r[key] for r in observations))
        return sorted(k for k in names if any(r[key].get(k) != base[key].get(k)
                                             for r in observations[1:]))
    return dict(pre_wake_differences=changed('pre_wake'), queue_differences=changed('queues'),
                enabled_censuses=sum(r['ring'] is not None for r in observations),
                boots=observations, firmware_excluded=False, mapping_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs', nargs='+', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(compare([observe(p) for p in args.logs]), indent=2))
    except (ValueError, OSError) as error:
        parser.error(str(error))
