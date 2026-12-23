"""Check whole-loop coverage independently of the bounded strip sample."""
import re
from pro121_pass import records

FIELDS = ('attempts', 'rectangles', 'retries', 'limits', 'sizes', 'controls',
          'strips', 'bytes', 'hits', 'unknown', 'stale', 'overrun',
          'max_wait_us', 'max_write_us')


def guard_records(text):
    # The physical GPU wake audit also uses pro121-guard: for its named
    # fields. Only the desktop produces positional rows. Preserve strict
    # rejection of duplicates, malformed rows and embedded tags.
    tag = 'pro121-guard:'
    audit = re.compile(r'pro121-guard: (?:awake_us=\d+ samples=\d+ complete=\d+ slot_us=\d+'
                       r'|block=\d+ point=\d+ extra=\d+ extra_us=\d+ start_us=\d+ end_us=\d+'
                       r' idle=\d+(?:,\d+){4})')
    lines = [line for line in text.splitlines() if tag in line and not audit.fullmatch(line)]
    return records('\n'.join(lines), tag, 5)


def has_coverage(text):
    return bool(guard_records(text)) or any(tag in text for tag in (
        'pro121-coverage:', 'pro121-drag-total:', 'pro121-drag-us:'))


def coverage(text, scan, writes, begin, end, vm):
    [(opened, closed, live, remaining, truncated)] = guard_records(text)
    if live or remaining or truncated or not 0 < opened <= begin < end <= closed:
        raise ValueError('invalid guard lifetime or incomplete detail')
    groups = records(text, 'pro121-coverage:', 15)
    if [g[0] for g in groups] != [0, 1, 2]:
        raise ValueError('missing coverage interval')
    shared = 'pro121-shared-wait:' in text
    phases = {}
    for label, row in zip(('startup', 'sample', 'sustained'), groups):
        t = phases[label] = dict(zip(FIELDS, row[1:]))
        n = t['rectangles']
        if (t['attempts'] != n+t['retries'] or t['retries'] > 8*n or
                t['sizes']+t['limits'] > n or t['controls'] != (n if vm else 0) or
                t['hits']+t['unknown'] > t['strips'] or max(t['overrun'], t['stale']) > n or
                not n <= t['strips'] or not t['strips']*4 <= t['bytes'] <= t['strips']*65536 or
                t['bytes']%4 or (n and not t['max_write_us'])):
            raise ValueError('inconsistent launch counters')
        if vm and ((t['retries']>n if shared else t['retries']!=n) or any(t[k] for k in ('hits','unknown','stale','overrun','limits','sizes'))):
            raise ValueError('VM must retry every rectangle without timing credit')
    raw = phases['sample']
    launch = scan['launch']
    if (raw['attempts'] != launch['attempts'] or raw['rectangles'] != launch['rectangles'] or
            raw['strips'] != len(writes) or raw['bytes'] != sum(4*w[5]*w[6] for w in writes) or
            raw['hits'] != len(scan['intersections']) or raw['unknown'] != len(scan['uncertain']) or
            raw['limits'] != sum(r['status']=='limit' for r in launch['rows']) or
            raw['sizes'] != sum(r['status']=='size' for r in launch['rows'])):
        raise ValueError('sample does not match aggregate')
    [(frames, size)] = re.findall(r'^deskd: exited frames=(\d+) fb_bytes=(\d+)$', text, re.M)
    if int(size) != sum(g['bytes'] for g in phases.values()):
        raise ValueError('desktop and guarded bytes differ')
    [(moves, events, releases, first, last, released)] = records(text,'pro121-drag-total:',6)
    [(dispatch, compose, upload, total, peak)] = records(text,'pro121-drag-us:',5)
    if (moves > min(int(frames), phases['sustained']['rectangles']) or
            not moves <= events <= 32*moves or total != dispatch+compose+upload or
            not peak <= total <= peak*moves or bool(releases) != bool(released) or
            (released and not end <= released <= closed) or
            (moves and not (end <= first <= last <= closed and 0 < total <= last-first)) or
            (not moves and (first or last or total))):
        raise ValueError('invalid sustained drag timings')
    queue = {}
    for name in ('oldest','latest'):
        rows = re.findall(r'^input-timing: queue-'+name+r' count=(\d+) mean_us=(\d+) max_us=(\d+)$',text,re.M)
        if rows:
            queue[name] = list(map(int, rows[-1]))
    return dict(phases=phases, bytes=int(size), frames=int(frames), duration_us=closed-opened,
                post_sample_us=closed-end, moves=moves, events=events, releases=releases,
                released_after_motion=bool(moves and released>=last), span_us=last-first,
                dispatch_us=dispatch, compose_us=compose, upload_us=upload,
                total_us=total, peak_us=peak, trackpad_queue=queue)
