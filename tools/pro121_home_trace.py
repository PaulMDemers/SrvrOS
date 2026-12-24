"""Decode a single archived Pro Home v2 wait trace after release verification."""
import json
import re
import sys
from pathlib import Path

SIZE = ('full', 'height', 'area', 'both')
TIME = ('retries', 'exhausted', 'long', 'remaining')
FAULTS = ('no_thread', 'other_writer', 'no_clock', 'unpaired_yield',
          'unpaired_clock', 'clock_order', 'pending', 'no_recheck')


def check(ok, message):
    if not ok:
        raise ValueError(message)


def rows(text, name):
    for line in re.findall(r'^pro121-home-' + name + r': (.*)$', text, re.M):
        result = {}
        for item in line.split():
            key, _, value = item.partition('=')
            check(key not in result and value, 'Malformed ' + name)
            result[key] = value if key == 'kind' else int(value)
            check(key == 'kind' or 0 <= result[key] < 2**64, 'Counter out of range')
        yield result


def decode(text):
    def one(name):
        records = list(rows(text, name))
        check(len(records) == 1, 'Expected one ' + name)
        return records[0]

    s, c, events, fallback = map(one, ('scan', 'charge', 'events', 'fallback'))
    check(s['updates'] and s['complete'] == s['clean'] == 1 and not (s['disabled'] or s['overrun']),
          'Review incomplete or disabled timing')
    check(c['charged_us'] == s['peak_us'] == sum(c[k + '_us'] for k in
          ('probe', 'return', 'loop', 'reentry', 'floor', 'unknown')), 'Peak phase sum')
    check(c['requested_us'] <= min(9980, s['peak_us']) and c['update'] <= s['updates'], 'Peak request')
    check(c['late_updates'] <= s['updates'] and bool(c['late_updates']) == (s['peak_us'] > 10000),
          'Late update count')
    failed = list(rows(text, 'incomplete'))
    check(events['version'] == 2 and events['closed'] == s['waits'], 'Unaccounted hint')
    check(len(failed) == events['kept'] == min(4, events['invalid']) and
          events['invalid'] == len(failed) + events['omitted'] <= events['closed'] and
          c['missing'] <= events['invalid'], 'Incomplete retention')
    check(c['missing'] or not c['unknown_us'], 'Unexplained missing time')

    def retry(r):
        check(1 <= r['update'] <= s['updates'] and 1 <= r['region'] <= 16 and
              1 <= r['attempt'] <= 8 and 0 < r['requested_us'] <= 9980, 'Retry identity')
        check(r['fault'] < 256 and r['siblings'] <= events['siblings'], 'Retry counters')
        r['reasons'] = [code for i, code in enumerate(FAULTS) if r['fault'] & (1 << i)]
        h, a, b, t = (r[k + '_us'] for k in ('hint', 'first', 'last', 'recheck'))
        check(h and (t >= h or (not t and r['fault'] & 128)), 'Retry boundaries')
        if t:
            r['elapsed_us'] = t - h
            r['excess_us'] = max(0, t - h - r['requested_us'])
        if r['fault']:
            return  # Never infer subintervals from a rejected sequence.
        check(r['tid'] and r['tid'] == r['return_tid'] and h <= a <= b <= t, 'Thread or clock')
        check(r['clocks'] == r['markers'] + 1 and r['markers'] == r['yields'] <= 3072,
              'Clock pairing')
        check(r['max_gap_us'] <= b-a and (not r['max_gap_us'] or
              a+r['max_gap_us'] <= r['gap_end_us'] <= b), 'Yield span')
        check(a-h <= c['return_us'] and b-a <= c['loop_us'] and t-b <= c['reentry_us'],
              'Retry exceeds phase total')
        r.update(return_us=a-h, loop_us=b-a, reentry_us=t-b)

    for item in failed:
        check(item['fault'], 'Unmarked failure')
        retry(item)
    check(len({(r['update'], r['region'], r['attempt']) for r in failed}) == len(failed),
          'Duplicate incomplete retry')
    worst = one('retry') if c['requested_us'] else {}
    if worst:
        retry(worst)
        check(worst['update'] == c['update'] and worst['requested_us'] <= c['requested_us']
              and (not worst['fault'] or c['missing']), 'Wrong peak retry')
    else:
        check(not list(rows(text, 'retry')), 'Unexpected retry')
    reasons = {}
    for b in rows(text, 'reason'):
        kind = b.pop('kind')
        check(kind not in reasons and kind in SIZE + TIME, 'Unexpected fallback reason')
        reasons[kind] = b
        n, w, h = b['count'], b['width'], b['height']
        check(all(b[k] <= n for k in ('near', 'multi', 'unstable', 'retried')), 'Reason totals')
        if not n:
            check(not any(b.values()), 'Nonempty zero bucket')
            continue
        check(0 < w <= 2560 and 0 < h <= 1600 and w*h <= b['pixels'] <= n*w*h and
              1 <= b['largest_update'] <= s['updates'], 'Invalid rectangle')
        size = ('full' if w*h == 2560*1600 else
                'both' if h > 1120 and w*h > 1850000 else
                'height' if h > 1120 else 'area' if w*h > 1850000 else None)
        if kind in SIZE:
            check(kind == size and not (b['retried'] or b['unstable'] or b['need_us'] or b['left_us']),
                  'Invalid size classification')
        else:
            check(not size and b['left_us'] <= 10000 and b['need_us'] and
                  (kind == 'retries' or b['need_us'] > b['left_us']), 'Invalid timing classification')
    check(set(reasons) == set(SIZE + TIME), 'Missing fallback bucket')
    check(sum(reasons[k]['count'] for k in SIZE) == s['size'] and
          sum(reasons[k]['count'] for k in TIME) == s['limit'], 'Fallback count mismatch')
    count = s['size'] + s['limit']
    check(fallback['updates'] <= min(s['updates'], count) and count <= 16*fallback['updates'],
          'Fallback update count')
    pixels = sum(b['pixels'] for b in reasons.values())
    frames = re.findall(r'^deskd: exited frames=(\d+) fb_bytes=(\d+)$', text, re.M)
    check(frames == [(str(s['updates']), str(4*(pixels + fallback['admitted_pixels'])))],
          'Desktop and recorder byte counts disagree')
    fallback.update(rectangles=count, pixels=pixels, reasons=reasons)
    return dict(scan=s, charge=c, retry=worst, events=events, incomplete=failed, fallback=fallback,
                review=bool(c['late_updates'] or events['invalid']))


if __name__ == '__main__':
    print(json.dumps(decode(Path(sys.argv[1]).read_text(errors='replace')), indent=2))
