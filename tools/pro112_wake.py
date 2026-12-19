"""Verify one Pro11,2 wake and report ring state without inferring ownership."""
import argparse
import json
from pathlib import Path
import re
import struct

from pro112_binding import require, reconstruct
import pro112_route

BASES = (0x2000, 0x12000, 0x1a000, 0x22000)
OFFSETS = [b+i for b in BASES for i in (0x30, 0x34, 0x38, 0x3c)]
OFFSETS += [0x4030, 0x2209c, 0x22074, 0x220c0, 0x22110, 0x22140]
HEADER = ('pro112-wake: v=1 ok=1 before=1 after=1 writes=2 ack=1 samples=2 stable=1 released=1 '
          'mapped=8 retired=8 clean=1 engine_writes=0 ownership=0')
BCS_HEADER = HEADER.replace('v=1', 'v=2').replace('mapped=8 retired=8', 'mapped=9 retired=9')
BCS_STATUS = 'pro112-bcs: v=1 backing=1 profile=1 engine_writes=0 fault_clears=0 ownership=0'
BCS_OFFSETS = OFFSETS + [0x120000, 0x120008, 0x4094, 0x4194, 0x4394, 0x4294]
RECIPE = (r'srvros\.storage=ram srvros\.workspace-volume=[0-9a-f]{8} srvros\.trackpad=gestures '
          r'srvros\.desktop=retina-trial srvros\.desktop-release=[0-9a-f]{16} '
          r'srvros\.vtd-window=pro112-no-read srvros\.pro112-wake=once')


def backing(raw):
    require(len(raw) == 524288*4, 'table length')
    for i, (word,) in enumerate(struct.iter_unpack('<I', raw)):
        address = (word & 0xfffff000) | ((word & 0x7f0) << 28)
        if 0x3ef0 <= i < 0x3f00:
            require(word == 0x7ba00001 + 4096*i, 'ring backing')
        else:
            require(not word & 1 or not 0x7f8f0000 <= address < 0x7f900000, 'ring alias')


def blitter_profile(values):
    pos, fifo = values[12], values[23]
    require(0 < pos < 65536 and not pos & 7 and fifo < 0xffffffff and (fifo & 127) > 20,
            'position or FIFO headroom')
    expected = [0]*12+[pos, pos, 0x3ef0000, 0xf001, 0, 512, pos, 0, 0, 0, 0, fifo, 0, 0, 0, 0]
    require(values == expected, 'blitter, FIFO debug or ring fault')
    return dict(position=hex(pos), fifo_raw=hex(fifo), fifo_free=fifo & 127, debug=0,
                faults=dict.fromkeys(('RCS', 'VCS', 'VECS', 'BCS'), 0))


PARK_HEADER = BCS_HEADER.replace('mapped=9 retired=9', 'mapped=10 retired=10').replace(
    'engine_writes=0', 'engine_writes=1')
PARK_STATUS = BCS_STATUS.replace('engine_writes=0', 'engine_writes=1')


def park_result(row):
    match = re.fullmatch(
        r'pro112-park: v=1 gate=verified backing=3 pre=1 attempts=1 control=0x000000000000f000 verified=2 ' +
        ' '.join(f'fifo{i}=(0x[0-9a-f]{{16}})' for i in range(3)) + r' restores=0 ownership=0', row)
    require(match, 'blitter disable or verification')
    fifo = [int(word, 0) for word in match.groups()]
    require(all(word < 0xffffffff and (word & 127) > 20 for word in fifo), 'park FIFO')
    return dict(control='0xf000', verified=2, fifo_free=[word & 127 for word in fifo],
                ring_pte_checks=3, restores=0)


def flip_result(row):
    fields = ('count0', 'count1', 'count2', 'first0', 'latch0', 'last0', 'first1', 'latch1', 'last1')
    m = re.fullmatch('pro112-flip: v=([12]) arms=2 latches=2 spans=3 pages=5303 ' +
                     ' '.join(k+r'=(\d+)' for k in fields), row)
    require(m, 'flip or prefetch coverage')
    version, c, d, e, a, b, f, g, h, j = map(int, m.groups())
    require(c < 0xffffffff-2 and (d, e) == (c+1, c+2), 'flip counters')
    hold = 300 if version == 2 else 60
    require(a < 0xffffffff-hold-40 and a <= f <= g < 0xffffffff-(43 if version == 2 else 100)
            and 1 <= b-a <= 4 and hold <= f-b and f-a <= hold+6 and
            1 <= h-g <= 4 and 3 <= j-h and j-g <= 9, 'latch or hold')
    return dict(version=version, counts=[c, d, e], latch_frames=[b-a, h-g], held_frames=[f-b, j-h],
                coverage_pages=5303, restored=True)


DUAL = 'pro112-dual: v=1 slots=2 first=81920 second=88064 pages=5175 tail=969 journal=12290'


def rehearsal_result(row, base, ticket, writes=0, *, dual=False):
    pages = 10350 if dual else 5175
    require(ticket > 0 and row == (
        f'pro112-rehearse: v=1 base={base:#018x} ticket={ticket} first=81920 bound={pages} restored={pages} '
        f'invalidations=2 checks=3 tables=2 done=1 plane_writes={writes} ownership=0'), 'GGTT rehearsal')
    result = dict(base=hex(base), slot='0x14000000', bound=pages, restored=pages, invalidations=2,
                table_comparisons=2, plane_writes=writes, retained_until_reset=True)
    if dual:
        result.update(second_slot='0x15800000', journal_words=12290)
    return result


def motion_result(rows, *, startup=False, immediate=False, live=False, forced=False, app_frames=0, desktop_us=0):
    frames = app_frames if app_frames else 90 if forced else 180 if live else 300
    writes = frames + 1
    base = 1 + (writes+3)//4
    require(not immediate or startup, "immediate requires scanlines")
    require(len(rows)==base+(52 if startup else 0), 'motion record count')
    match = re.fullmatch(f'pro112-motion: v=1 arms={writes} latches={writes} spans={writes+1} pages=5303 '
                         r'count0=(\d+) count1=(\d+) first=(\d+) last=(\d+)', rows[0])
    require(match, 'motion handback')
    start, end, first, last = map(int, match.groups())
    require(end==start+writes and end<0xffffffff and first<last<0xffffffff, 'motion counters')
    intervals, waits = [], []
    for i in range(0,writes,4):
        row = re.fullmatch(f'pro112-motion-frames: index={i} data=(0x[0-9a-f]{{16}})', rows[1+i//4])
        require(row, 'motion frame record')
        word = int(row[1], 0)
        for j in range(i,min(i+4,writes)):
            gap, wait = divmod(word & 65535, 256)
            require(1<=wait<=4 and gap<255 and (j or not gap), 'motion latch')
            intervals.append(gap+wait)
            waits.append(wait)
            word >>= 16
        require(not word, 'motion record padding')
    extra = {}
    stationary = 0
    if startup:
        from pro112_startup import decode
        scans = decode(rows[base:], first, intervals, waits, immediate=immediate)
        stationary = scans[0]['hold']+scans[1]['hold']
        require(scans[-1]['latch']+scans[-1]['hold'] == last, 'startup restore end')
        extra.update(scans=scans, stationary=stationary)
    restored = last-first-sum(intervals)-stationary
    require(3<=restored<=9-waits[-1], 'motion restore hold')
    return dict(frames=frames, plane_writes=writes, restored_frames=restored, counts=[start,end],
                max_latch=max(waits), missed_refreshes=sum(intervals[1:frames])-(frames-1),
                max_interval=max(intervals[1:frames]), intervals=intervals, latch_frames=waits, **extra)


def interactive_motion(rows, frames):
    writes = frames+1
    require(len(rows)==2, 'interactive summary length')
    counters = re.fullmatch(f'pro112-motion: v=1 arms={writes} latches={writes} spans={writes+1} pages=5303 '
                            r'count0=(\d+) count1=(\d+) first=(\d+) last=(\d+)', rows[0])
    waits = re.fullmatch(r'pro112-latches: one=(\d+) two=(\d+) three=(\d+) four=(\d+) restored=(\d+)', rows[1])
    require(counters and waits, 'interactive latch summary')
    start,end,first,last = map(int,counters.groups())
    *histogram,hold = map(int,waits.groups())
    require(end==start+writes and end<0xffffffff and sum(histogram)==writes and 3<=hold<=6
            and first+sum(i*n for i,n in enumerate(histogram,1))+hold<=last<0xffffffff, 'interactive counter drift')
    return dict(frames=frames,plane_writes=writes,counts=[start,end],latches=histogram,restored_frames=hold)


def observation(boot, final, *, park=False, rehearse=False, flip=False, dual=False, startup=False, immediate=False, composite=False, live=False, forced=False, app_frames=0, desktop_us=0):
    def records(text):
        return [x for x in text.splitlines() if x.startswith(('pro112-wake', 'pro112-engine', 'pro112-bcs', 'pro112-park', 'pro112-rehearse', 'pro112-flip', 'pro112-dual', 'pro112-motion', 'pro112-latches:', 'pro112-start:', 'pro112-scan:', 'pro112-composite:'))]
    rows = records(boot)
    require(not flip or rehearse, 'flip requires binding')
    require(not dual or rehearse, 'dual requires binding')
    motion = dual and flip
    require(not startup or motion, "startup requires motion")
    extended = park or rows[:1] == [BCS_HEADER]
    offsets = BCS_OFFSETS if extended else OFFSETS
    header = PARK_HEADER if park else BCS_HEADER if extended else HEADER
    if rehearse:
        require(park and len(rows) > 3, 'missing park or rehearsal')
        pages = 31 if motion else 25 if flip or dual else 19
        header = header.replace('mapped=10 retired=10', f'mapped={pages} retired={pages}')
    require(rows == records(final), 'snapshot mismatch')
    if extended:
        require(rows[1:2] == [PARK_STATUS if park else BCS_STATUS], 'blitter qualification')
        rows.pop(1)
    if park:
        require(len(rows) > 1, 'missing park receipt')
        disabled = park_result(rows.pop(1))
    if rehearse:
        table, base = reconstruct(boot, pages=10350 if dual else 5175)
        bind, = [x for x in boot.splitlines() if x.startswith('pro112-bind: ')]
        ticket = int(dict(field.split('=') for field in bind.split()[1:])['ticket'])
        if dual:
            require(len(rows)>1 and rows.pop(1)==DUAL, 'dual geometry')
        rehearsal = rehearsal_result(rows.pop(1), base, ticket, app_frames+1 if app_frames else 91 if forced else 181 if live else 301 if motion else 2 if flip else 0, dual=dual)
    if composite:
        require(immediate and startup and motion and len(rows)>1 and rows.pop(1)==
                'pro112-composite: v=1 scene=deskd logical=1440x900 scale=2 produced=300 refused=0',
                'incomplete compositor sequence')
    if desktop_us:
        require(motion and app_frames, 'interactive session requires live frames')
        display = interactive_motion(rows[1:3],app_frames)
        del rows[1:3]
    elif motion:
        stop = 54+(app_frames+4)//4 if app_frames else 77 if forced else 100 if live else 130 if startup else 78
        display = motion_result(rows[1:stop], startup=startup, immediate=immediate, live=live, forced=forced, app_frames=app_frames)
        if composite:
            display['compositor'] = dict(scene='deskd', logical=[1440,900], scale=2,
                                         drag=100, resize=100, scroll=100)
        del rows[1:stop]
    elif flip:
        require(len(rows)>1, 'missing flip')
        display = flip_result(rows.pop(1))
    require(len(rows) == 2+2*len(offsets) and rows[0] == header, 'wake handback')
    require(boot.index('pro112-fw-word: phase=1 index=12 ') < boot.index(header) and
            final.index(rows[-1]) < final.index('pro112-gt-auto:'), 'wake order')
    m = re.fullmatch(r'pro112-wake-state: start=(\d+) end=(\d+) acquire=(\d+) release=(\d+) ' +
                     ' '.join(k+r'=(0x[0-9a-f]{16})' for k in
                              ('first_req', 'first_ack', 'on_req', 'on_ack', 'thread', 'final_req', 'final_ack')),
                     rows[1])
    require(m, 'wake state')
    start, end, on, off, req, ack, held, ready, thread, last, clear = (int(x, 0) for x in m.groups())
    budget = 205000 if rehearse else 15000
    if startup and not desktop_us:
        scans = display['scans']
        require(start <= scans[0]['store']['lo_us'] and scans[-1]['accepted']['hi_us'] <= end, 'scan deadline')
    if desktop_us:
        require(end-start>=desktop_us, 'interactive duration')
        budget = desktop_us+68005000
    elif motion:
        budget = 26005000 if app_frames else 8005000
        # Both broker transcripts must already pass the minute profile.
        if app_frames and 'gap112-profile: seconds=60 limit=3700 unit_us=8' in boot.splitlines():
            budget = 68005000
    elif flip:
        budget = 6005000 if display['version'] == 2 else 1505000
    require(0 < start < end <= start+budget and 1 <= on <= 4096 and 1 <= off <= 4096, 'deadline')
    require(req <= 1 and ack <= 1 and (on > 1 or req == ack == 1) and held == ready == 1 and
            thread < 0xffffffff and not thread & 7 and last == clear == 0, 'request or release')
    phases = []
    for p in range(2):
        values = []
        for j, offset in enumerate(offsets):
            m = re.fullmatch(f'pro112-engine: phase={p} index={j} offset={offset:#018x} ' +
                             r'value=(0x[0-9a-f]{16})', rows[2+len(offsets)*p+j])
            require(m and int(m[1], 0) < 0xffffffff, 'engine sample')
            values.append(int(m[1], 0))
        phases.append(values)
    require(phases[0] == phases[1], 'engine drift')
    rings = {}
    for i, name in enumerate(('RCS', 'VCS', 'VECS', 'BCS')):
        tail, head, address, ctl = values[4*i:4*i+4]
        rings[name] = dict(base=hex(BASES[i]), tail=hex(tail), head=hex(head), start=hex(address),
                           control=hex(ctl), enabled=bool(ctl & 1),
                           equal_offsets=(tail & 0x1ffff8) == (head & 0x1ffffc))
    bcs = dict(zip(('mode', 'active', 'instpm', 'state', 'batch'), map(hex, values[17:22]), strict=True))
    bcs.update(idle_bit=bool(values[17] & 512), stop_bit=bool(values[17] & 256))
    if extended:
        bcs.update(blitter_profile(values))
        backing(table if rehearse else reconstruct(boot)[0])
    result = dict(elapsed_us=end-start, acquire_polls=on, release_polls=off, first=[req, ack],
                thread=hex(thread), released=True, rings=rings, arbitration=hex(values[16]),
                blitter=bcs, engine_writes=int(park), hardware_ownership=False)
    if park:
        result['park'] = disabled
        result['rings_before_disable'] = result.pop('rings')
    if rehearse:
        result['rehearsal'] = rehearsal
    if flip:
        result['motion' if motion else 'flip'] = display
    return result


def verify(folder, *, held_exit=False):
    profile = pro112_route.verify(folder)
    boot, final = [(folder/name).read_text() for name in ('boot.log', 'exit.log')]
    cmd, = [x.removeprefix('cmdline: ') for x in boot.splitlines() if x.startswith('cmdline: ')]
    composite = cmd.endswith(" srvros.pro112-composite=once")
    queued = cmd.endswith(" srvros.pro112-present=once")
    live = cmd.endswith(" srvros.pro112-live=once")
    forced = cmd.endswith(" srvros.pro112-forced=once")
    unified = cmd.endswith(" srvros.pro112-interactive=full")
    home = unified or cmd.endswith(" srvros.pro112-interactive=home")
    interactive = home or cmd.endswith(" srvros.pro112-interactive=once")
    apps = cmd.endswith(" srvros.pro112-apps=once")
    require(not held_exit or apps, "held exit requires applications profile")
    immediate = interactive or apps or forced or live or queued or composite or cmd.endswith(" srvros.pro112-immediate=once")
    startup = immediate or cmd.endswith(' srvros.pro112-startup=once')
    motion = startup or cmd.endswith(' srvros.pro112-motion=once')
    flip = motion or cmd.endswith(' srvros.pro112-flip=once')
    dual = motion or cmd.endswith(' srvros.pro112-dual=once')
    rehearse = dual or flip or cmd.endswith(' srvros.pro112-rehearse=once')
    park = rehearse or cmd.endswith(' srvros.pro112-park=once')
    recipe = RECIPE.replace('pro112-wake', 'pro112-park') if park else RECIPE
    if rehearse:
        option = 'pro112-motion' if motion else 'pro112-dual' if dual else 'pro112-flip' if flip else 'pro112-rehearse'
        if startup:
            option = 'pro112-interactive' if interactive else 'pro112-apps' if apps else 'pro112-forced' if forced else 'pro112-live' if live else 'pro112-present' if queued else 'pro112-composite' if composite else 'pro112-immediate' if immediate else 'pro112-startup'
        recipe = RECIPE.replace('pro112-no-read', 'pro112-read-only').replace('pro112-wake', option)
    if home:
        recipe = recipe.replace('pro112-interactive=once','pro112-interactive=full' if unified else 'pro112-interactive=home')
        from pro112_broker import verify_home
        require(verify_home(boot,vm=False,unified=unified)==verify_home(final,vm=False,unified=unified), 'Home snapshots differ')
    require(re.fullmatch(recipe, cmd) and final.splitlines().count('retina-trial: boot options='+cmd) == 1,
            'wake recipe')
    flags = dict(park=park, rehearse=rehearse, flip=flip, dual=dual)
    if startup:
        flags.update(startup=True, immediate=immediate, composite=composite)
    if interactive or apps or live or forced:
        from pro112_broker import verify as broker
        proof = broker(boot, live=live, forced=forced, apps=apps, interactive=interactive, held_exit=held_exit)
        require(proof == broker(final, live=live, forced=forced, apps=apps, interactive=interactive, held_exit=held_exit), 'live lease mismatch')
        flags.update(live=live, forced=forced, app_frames=proof['frames'] if apps or interactive else 0,
                     desktop_us=proof['elapsed_us'] if interactive else 0)
    result = dict(session=profile['session'], wake=observation(boot, final, **flags))
    if interactive or apps or live or forced:
        result['broker'] = proof
    if queued:
        from pro112_broker import verify as broker
        result['broker'] = broker(boot, queued=True)
        require(result['broker'] == broker(final, queued=True) and
                [s for s in final.splitlines() if s.startswith('pro112-queue-end:')] ==
                ['pro112-queue-end: freed=1'], 'queue retirement')
    return result


def compare(folder, prior):
    first, second = verify(prior), verify(folder)
    pro112_route.compare(pro112_route.verify(prior), pro112_route.verify(folder))
    def recipe(path):
        cmd, = [x for x in (path/'boot.log').read_text().splitlines() if x.startswith('cmdline: ')]
        return cmd
    require(recipe(folder) == recipe(prior), 'different image or volume')
    profiles = [result['wake']['blitter'] for result in (first, second)]
    require(all('fifo_free' in x for x in profiles), 'need two blitter runs')
    return dict(second, comparison_session=first['session'],
                positions=[x['position'] for x in profiles], fifo_free=[x['fifo_free'] for x in profiles])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--compare', type=Path)
    parser.add_argument('--held-exit', action='store_true',
                        help='Require primary button down at timed application exit (native replay only)')
    args = parser.parse_args()
    if args.compare and args.held_exit:
        parser.error('Use --held-exit with a single session')
    print(json.dumps(compare(args.folder, args.compare) if args.compare else verify(args.folder, held_exit=args.held_exit), indent=2))
