"""Offline gap report for the Pro12,1 private pair. Never issues an admission."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from bcm43602_inventory import inventory, isolation_observation
from intel_display_capture import pro121_page, pro121_session
from pro121_exclusion import coverage
from pro121_balance_trial import distribution, replay_logs as balance_replay
from pro121_cache_trial import replay_logs as cache_replay
from pro121_damage import RECORDED, STEPS as DAMAGE_STEPS, fixture as damage_fixture
from pro121_damage_trial import replay_logs as damage_replay, summary as damage_summary
from pro121_held_trial import replay_logs as held_replay
from pro121_hybrid_trial import replay_logs as hybrid_replay
from pro121_paths_trial import replay_logs as paths_replay
from pro121_publish_trial import replay_logs as publish_replay
from pro121_efi_report import FILES, verify_snapshots
from pro121_queue_review import compare, review_logs
from pro121_reader_report import replay as reader_replay
from pro121_select_trial import CASES, replay_logs as select_replay
from pro121_shapes import CASES as SHAPE_CASES, ROUNDS, TOTAL as SHAPE_STEPS
from pro121_shapes_trial import replay_logs as shapes_replay

# Pin the cumulative exit snapshots from this review independently of the
# workspace manifest. A new profile or new evidence needs a separate review.
CAPTURES = {
    'fourth': ('5867ae203e463aa4', 'd8c49b010b551880f31f9c9b41b82c9d3fa9899e0dcf91847cdc01f22cc48c94'),
    'stream': ('7808a276ec364cc6', 'f488afeceea3f65074ef5fbeb8ec7121da4a01ffbefc78608f936c7322af6f01'),
    'compare': ('7431edf0a2f5341f', '4b466bd5a057699f7e42dc5d73cbe9dfa846cc204c575da7c8aeea23a0a21e3c'),
    'linear': ('e94df44528f72134', '76392b9050ea7135c2aff82d6c443ff463166a756fe847276a32ccc7febf1af9'),
    'cache': ('a5fd425aab55b9ec', 'f5aef3d8d7385922eb11d10d36f912de97da9631b23035a857cfb39a2e4d7381'),
    'publish': ('20b7a3f05bfc12c0', '4830e35fff2121dd55d53b48da164da251a5c823cda5628f36fe979d417c8de5'),
    'shapes': ('9c3c012beb99385f', '3b1d6b3cade5e904ce6218599f124bae324ee9fca954b17089994b722431839d'),
    'damage': ('d870fe48f73f6717', 'e3c52106a5fa5f97da203d1393e517a56f8bcc8f628aff0435171e6c829697f5'),
    'hybrid': ('7ccfd60833f6eb64', '4179be83d92371289817c2f360536c21c569c8d047d8333adbf88378f3eafced'),
    'paths': ('ac4aeecf98cb8298', '0ef5da20390efa4e10f749c4b4340c7c9c022671ec189a75edd1feaf736acaeb'),
    'balance': ('4b2de416729cf788', '0d7eff223ebf2189d60adfd2e419c83a10a00abe804278ca3e52092c7e44a97a'),
    'select': ('eb34a1772b059b4e', '419f0ab43319f65c68096b6a8cd40ee44d178e62a3ca85dfc1160588a34dd986'),
    'held': ('93420046c87e5a28', 'f1e8e8de60b70dae847379b948128eeddd9cbf048d0b75cd0c9ce4024b13f0a7'),
    'pat': ('eb7f90cfdd1a7c34', '8f3396147a1e9ea6217c68f58f38977c97ec38e01cfc5113eea5add210ffe9b5'),
    'psr-dry': ('b2b455c25ea517ed', 'a4eafa8cfc810f05414ac9de9034ee23300da6df127daf5366764ddc6133e561'),
}


PASSIVE_PROFILES = ('cache', 'publish', 'select', 'balance', 'paths', 'hybrid', 'damage', 'shapes')
PAIR_PROFILES = ('fourth', *PASSIVE_PROFILES, 'held', 'pat')


def validate_logs(session, logs, hashes, release, digest):
    last = verify_snapshots(session, logs, release)
    prefix = f'srvros-work/Logs/{session}/'
    for name in FILES:
        if hashlib.sha256(logs[name]).hexdigest() != hashes[prefix + name]:
            raise ValueError(f'changed {name}')
    if (hashlib.sha256(last).hexdigest() != digest or
            re.findall(rb'^workspace-log: directory=(\S+)', last, re.M) !=
            [('/work/' + prefix.rstrip('/')).encode()]):
        raise ValueError('unexpected archive or session')


def archive(root, profile):
    release, digest = CAPTURES[profile]
    run = root / f'{profile}-{release}'
    launch = json.loads((run / 'launch.json').read_text())
    receipt = json.loads((run / 'return.json').read_text())
    session = Path(receipt['session']).name
    desktop = profile in PAIR_PROFILES
    if (not re.fullmatch('session-[0-9a-f]{16}-[0-9a-f]{2}', session)
            or launch['model'] != 'MacBookPro12,1' or launch['workspace'] != '8adf57e0'
            or release != launch['release'] or release != receipt['release']
            or not launch['boot_id'] or not receipt['boot_id'] or launch['boot_id'] == receipt['boot_id']
            or receipt['session'] != (f'srvros-work/Logs/{session}' if desktop else session)
            or (desktop and (receipt['efi_verified'] is not True or receipt['pending'] is not False))
            or (not desktop and receipt['status'] != 'consistent')):
        raise ValueError(f'unexpected {profile} receipt')
    folder = (run if desktop else run / 'evidence') / session
    logs = {name: (folder / name).read_bytes() for name in FILES}
    validate_logs(session, logs, json.loads((run / 'workspace-after.json').read_text()), release, digest)
    return session, receipt['boot_id'], logs, receipt


def desktop_evidence(text, release):
    data = pro121_session(text, release, require_pair=True, require_retirement=True,
                          require_init=True, require_port=True)
    dma = isolation_observation([s for s in text.splitlines() if s.startswith('bcm43602-dma:')], release)
    ram, cpu = data['private_ram'], data['cpu_observation']
    completion, policy = data['retirement_observation'], data['initialization']
    if not (text.index('pro121-cpu: result=') < text.index('pro121-pair:') <
            text.index('pro121-private: phase=6') < text.index('pro121-gt: enter') <
            text.index('pro121-retire: samples=')):
        raise ValueError('unexpected lifetime order')
    if (data['scanout_ownership'] or ram['gpu_bound'] or ram['ownership_verified'] or ram['flip_allowed']
            or completion['obligations_open'] != 255 or completion['readers_retired']
            or completion['invalidation_issued'] or policy['mapping_allowed']
            or policy['retirement_allowed'] or policy['firmware_excluded'] or policy['peers_excluded']
            or dma['translation'] or dma['live_allowed'] or data['shared_page']['reuse_allowed']):
        raise ValueError('outside the observation-only contract')
    views = cpu['cache_policies']
    if views != [[[0, 6, 0], [0, 4, 0], [0, 7, 0], [0, 0, 0]]]*2:
        raise ValueError('cache profile changed')
    return dict(private_ram=ram, released_before_gt_survey=True,
                sampled_spare_and_aperture=views, strict_uc_indices=cpu['strict_uc_indices'],
                mmio_policy_proven=False, device_visibility_proven=False,
                primary_active=completion['primary'], engine_wait_and_pending=completion['engines'],
                open_obligations=completion['obligations_open'], readers_retired=completion['readers_retired'],
                shared_references=data['shared_page']['total_references'],
                other_master_enables=dma['other_masters'], translation=dma['translation'],
                queue_policy=policy)


def cache_evidence(session, logs, release, receipt):
    observed = cache_replay(session, logs, release)
    if receipt['cache'] != observed:
        raise ValueError('cache receipt disagrees with archived observations')
    if (observed['grants'] or observed['gpu_visibility_verified'] or observed['flip_allowed']
            or observed['wb_pages'] != 8320 or observed['strict_uc_indices'] != [3, 6, 7]):
        raise ValueError('outside the unbound cache observation contract')
    return dict(observed, continuous_exclusion_proven=False)


def publish_evidence(session, logs, release, receipt):
    observed = publish_replay(session, logs, release)
    if observed != receipt.get('publish'):
        raise ValueError('publication receipt disagrees with archived observations')
    return publication_summary(observed)


def publication_summary(observed):
    cache = observed['cache']
    if (observed['primary_flags_and'] != 1 or observed['primary_flags_or'] != 1 or
            not observed['cpu_readback'] or observed['device_readbacks'] or
            observed['display_policy_verified'] or observed['gpu_visibility_verified'] or
            observed['grants'] or observed['flip_allowed'] or cache['wb_pages'] != 8320 or
            cache['strict_uc_indices'] != [3, 6, 7] or cache['gpu_visibility_verified'] or
            cache['grants'] or cache['flip_allowed']):
        raise ValueError('outside the pinned CPU publication contract')
    # The diagnostic interleaves both patterns within each band. Sums
    # describe work per pattern, never a timed frame or display deadline.
    tests = observed['tests']
    if [(t['slot'], t['band'], t['generation']) for t in tests] != [
            (s, b, g) for s in range(2) for b in range(3) for g in range(2)]:
        raise ValueError('unexpected publication order')
    totals = []
    for slot in range(2):
        for generation in range(2):
            group = [t for t in tests if t['slot'] == slot and t['generation'] == generation]
            keys = ('pixels', 'padding_words', 'lines', 'fill_us', 'flush_us', 'verify_us')
            sums = {key: sum(t[key] for t in group) for key in keys}
            if (sums['pixels'], sums['padding_words'], sums['lines']) != (4096000, 163840, 266240):
                raise ValueError('incomplete publication coverage')
            totals.append(dict(slot=slot, generation=generation, **sums))
    return dict(observed, pattern_totals=totals, continuous_exclusion_proven=False)


def flush_summary(observed, saved, expected_steps):
    if observed != saved:
        raise ValueError('selective receipt disagrees with archived observations')
    baseline = publication_summary(dict(observed['baseline'], cache=observed['cache']))
    if (not observed['cpu_readback'] or observed['device_readbacks'] or
            observed['gpu_visibility_verified'] or observed['grants'] or observed['flip_allowed']
            or len(observed['measurements']) != expected_steps):
        raise ValueError('outside the selective CPU flush contract')
    return dict(observed, pattern_totals=baseline['pattern_totals'], continuous_exclusion_proven=False)


def damage_evidence(session, logs, release, receipt):
    result = flush_summary(damage_replay(session, logs, release), receipt.get('damage'), 2*DAMAGE_STEPS)
    return trace_evidence(result, tiles_first=False)


def shapes_evidence(session, logs, release, receipt):
    result = flush_summary(shapes_replay(session, logs, release), receipt.get('shapes'), SHAPE_STEPS)
    result['line_choice'] = line_choice(result['matched'])
    return trace_evidence(result, tiles_first=True)


def line_choice(matched):
    """Score the no-line-saving rule offline. Omit the two existing full routes."""
    choices = {'whole': [], 'selective': []}
    cases = [case for levels in matched['by_shape'].values() for case in levels]
    if len(cases) != SHAPE_CASES or matched['policy_changed']:
        raise ValueError('unexpected matched replay')
    for case in cases:
        pairs = case['pairs']
        if len(pairs) != ROUNDS or sorted(p['first'] for p in pairs) != ['hybrid']*3+['tiles']*3:
            raise ValueError('unbalanced shape comparison')
        if case['result'] == 'already_whole':
            continue
        for p in pairs:
            if not 0 < p['lines'] <= 64*p['tiles'] or p['tiles_saved_us'] != p['hybrid_us']-p['tiles_us']:
                raise ValueError('inconsistent matched pair')
            if p['lines'] == 64*p['tiles']:
                choices['whole'].append(p['tiles_saved_us'])
            else:
                choices['selective'].append(-p['tiles_saved_us'])
    if sum(map(len, choices.values())) != (SHAPE_CASES-2)*ROUNDS:
        raise ValueError('unexpected full route count')
    return {policy: dict(count=len(deltas), wins=sum(d > 0 for d in deltas), ties=deltas.count(0),
                         saved_vs_other_us=sum(deltas), lost_on_misses_us=-sum(d for d in deltas if d < 0))
            for policy, deltas in choices.items()}


def aligned_updates(groups):
    """Conservative, per-slot estimate without scanning line masks."""
    aligned = [True, True]
    for i, group in enumerate(groups):
        if any(x%128 or w%128 or y%8 or h%8 for x, y, w, h in group):
            aligned = [False, False]
        yield aligned[i%2]
        aligned[i%2] = True


def trace_evidence(result, *, tiles_first):
    rows = result['measurements']
    a, b = rows[:DAMAGE_STEPS], rows[DAMAGE_STEPS:2*DAMAGE_STEPS]
    pairs = list(zip(b, a) if tiles_first else zip(a, b))
    for i, (h, t) in enumerate(pairs):
        if (h['index'] != i or t['index'] != i or h['slot'] != i%2 or t['slot'] != i%2 or
                h['route'] not in ('full', 'selective') or t['route'] != 'tiles' or h['lines'] > t['lines']):
            raise ValueError('mismatched damage pair')
    recorded = pairs[:RECORDED]
    if (sum(h['rectangles'] for h, _ in recorded) != 933 or
            sum(h['rectangles'] > 1 for h, _ in recorded) != 145 or
            damage_summary(recorded) != result['summary']['recorded'] or
            damage_summary(pairs[:RECORDED+1]) != result['summary']['with_drain']):
        raise ValueError('unexpected recorded damage coverage')
    # Keep the last drain, stress cases and pattern restoration outside the trace.
    result['fewer_lines'] = damage_summary([(h, t) for h, t in recorded if h['lines'] < t['lines']])
    result['same_lines'] = damage_summary([(h, t) for h, t in recorded if h['lines'] == t['lines']])
    result['selective_same_lines'] = damage_summary(
        [(h, t) for h, t in recorded if h['route'] == 'selective' and h['lines'] == t['lines']])
    aligned = [(h, t) for (h, t), whole in zip(recorded, aligned_updates(damage_fixture()[:RECORDED]), strict=True)
               if whole and h['route'] == 'selective']
    if any(h['lines'] != t['lines'] for h, t in aligned):
        raise ValueError('aligned decision would copy extra lines')
    result['aligned_selective'] = damage_summary(aligned)
    result['pressure_only'] = damage_summary(pairs[RECORDED+1:-2])
    return result


def alternating_summary(observed, saved):
    result = flush_summary(observed, saved, 378)
    if (result['warmup_pairs'] != 1 or result['measured_pairs'] != 20 or
            set(result['summary']) != set(CASES)):
        raise ValueError('unexpected alternating comparison coverage')
    return result


def balance_evidence(session, logs, release, receipt):
    return alternating_summary(balance_replay(session, logs, release), receipt.get('balance'))


def paths_evidence(session, logs, release, receipt):
    return complete_summary(paths_replay(session, logs, release), receipt.get('paths'))


def hybrid_evidence(session, logs, release, receipt):
    result = complete_summary(hybrid_replay(session, logs, release), receipt.get('hybrid'))
    # Keep the six correctness checks out of the paired timing series.
    if [(r['slot'], r['route'], r['copied_lines']) for r in result['transitions']] != [
            (0, 'selective', 48), (1, 'full', 256000), (0, 'full', 256000),
            (1, 'selective', 1), (0, 'full', 256000), (1, 'full', 256000)]:
        raise ValueError('unexpected hybrid transitions')
    return result


def complete_summary(observed, saved):
    result = alternating_summary(observed, saved)
    phases = {'mark_us', 'copy_flush_us', 'update_us', 'verify_us'}
    if any(set(summary) != phases for summary in result['summary'].values()):
        raise ValueError('expected complete CPU update timings')
    # Include deferred work in the same pair before taking a median.
    # These sums describe the scripted steps only, never frame latency.
    result['paired_sequence_savings_us'] = {}
    for label, cases in [('drag_reversal_catch_up', ('drag', 'reversal', 'catch_up')),
                         ('both_full_updates', ('full', 'full_catch_up')), ('script', CASES)]:
        series = [result['summary'][k]['update_us']['paired_deltas'] for k in cases]
        if any(len(values) != 20 for values in series):
            raise ValueError('missing paired update timing')
        result['paired_sequence_savings_us'][label] = distribution(map(sum, zip(*series)))
    return result


def select_evidence(session, logs, release, receipt):
    observed = select_replay(session, logs, release)
    n = len(CASES)
    result = flush_summary(observed, receipt.get('select'), 2*n)
    runs = observed['measurements']
    # One sample per policy. Retain signed differences, including regressions.
    pairs = []
    for i, case in enumerate(CASES):
        tile, line = runs[i], runs[n+i]
        if (any(r['case'] != case or r['slot'] != i % 2 for r in (tile, line)) or
                (tile['policy'], line['policy']) != ('tiles', 'lines') or
                tile['dirty_lines'] != line['dirty_lines'] or tile['tiles'] != line['tiles'] or
                tile['flushed'] != tile['tiles']*64 or line['flushed'] != line['dirty_lines']):
            raise ValueError('unmatched selective samples')
        pairs.append(dict(case=case, slot=tile['slot'],
                          fewer_lines=tile['flushed']-line['flushed'],
                          tile_minus_line_flush_us=tile['flush_us']-line['flush_us'],
                          tile_minus_line_update_us=tile['update_us']-line['update_us']))
    return dict(result, comparisons=pairs)


def held_evidence(session, logs, release, receipt, *, pat=False):
    observed = held_replay(session, logs, release, pat=pat)
    profile = 'pat' if pat else 'held'
    if observed != receipt.get(profile) or ('pat' in observed) != pat:
        raise ValueError(f'{profile} receipt disagrees with archived observations')
    cache, policy = observed['cache'], observed['queue_policy']
    if (cache['wb_pages'] != 8320 or len(cache['elapsed_us']) != 3 or
            cache['strict_uc_indices'] != [3, 6, 7] or cache['grants'] or
            cache['gpu_visibility_verified'] or cache['flip_allowed'] or
            observed['private_walks'] != 6 or observed['open_obligations'] != 255 or
            observed['readers_retired'] or observed['continuous_exclusion_proven'] or
            observed['gpu_visibility_verified'] or observed['flip_allowed'] or
            policy['state'] != 'preserve_disabled' or policy['mapping_allowed'] or
            policy['retirement_allowed'] or policy['firmware_excluded'] or policy['peers_excluded']):
        raise ValueError('outside the pinned held survey contract')
    if pat:
        # This pin describes one physical boot. Other tables are valid
        # inputs to the generic decoder and need a separate review.
        table = observed['pat']
        windows = table['windows']
        expected = [dict(index=i, raw=3, type='WB', target_bits=0, age_bits=0) for i in range(8)]
        if (table['entries'] != expected or len(windows) != 2 or
                any(w['low'] != 0x03030303 or w['high'] != 0x03030303 for w in windows) or
                table['cpu_index'] != 3 or table['reads'] != 8 or table['writes'] or table['grants'] or
                table['atomic'] or table['ggtt_selection_verified'] or table['visibility_proven']):
            raise ValueError('outside the pinned graphics PAT observation contract')
        return dict(observed, same_allocation_generation=True, matches_documented_default=True,
                    burst_us=[w['end'] - w['begin'] for w in windows],
                    unobserved_us=windows[1]['begin'] - windows[0]['end'])
    return dict(observed, same_allocation_generation=True)


# The passive cache boot held the measured pair across two CPU checkpoints.
# Require exact order. The remapper observations precede both checkpoints,
# and the later requester report follows RAM release.
PAIR_ORDER = (
    'bcm43602-dma: sample=0 ', 'bcm43602-dma: sample=1 ', 'bcm43602-engines: complete=',
    'pro121-private: begin ', 'pro121-page: sample=0 ', 'pro121-private: checkpoint=0 ',
    'pro121-page: sample=1 ', 'pro121-cache: checkpoint=0 ', 'pro121-scan-end: checkpoint=0 ',
    'pro121-page: sample=2 ', 'pro121-private: checkpoint=1 ', 'pro121-page: sample=3 ',
    'pro121-cache: checkpoint=1 ', 'pro121-scan-end: checkpoint=1 ', 'pro121-private: phase=6 ',
    'bcm43602-pin: held=', 'bcm43602-peers: count=',
)


def pair_interval(text):
    rows = [s for s in text.splitlines() if s.startswith(PAIR_ORDER)]
    if len(rows) != len(PAIR_ORDER) or any(not s.startswith(prefix) for s, prefix in zip(rows, PAIR_ORDER)):
        raise ValueError('unexpected private pair observation order')
    times = re.findall(r'^pro121-cache: checkpoint=[01] .* begin=(\d+) end=(\d+)$', text, re.M)
    if len(times) != 2 or not 0 < int(times[0][0]) < int(times[0][1]) < int(times[1][0]) < int(times[1][1]):
        raise ValueError('invalid CPU census times')
    return int(times[1][0]) - int(times[0][1])


def peer_evidence(text, release):
    gap = pair_interval(text)
    requester = pro121_page(text)
    dma = inventory(text, release, require_pins=True)
    peer = coverage(dma)
    if (dma['domain_verified'] or dma['translation'] or dma['live_allowed'] or
            dma['audit']['quiescence_verified'] or requester['hardware_owner'] or
            requester['ggtt_writes'] or requester['pending'] or
            not all(requester[k] for k in ('bus_master', 'asls_nonzero', 'swsci_nonzero'))):
        raise ValueError('unexpected cache boot peer profile')
    return dict(cpu_census_gap_us=gap, gpu_endpoint_samples=4, endpoint=requester,
                dma_samples_before_allocation=2, dma_samples_during_pair=0,
                peer_inventory=peer, firmware_exclusion_proven=False, dma_exclusion_proven=False)


def slot_evidence(text, profile):
    """Review the pinned unbound profiles, one boot at a time.

    Phase 6 is reached after returning RAM.
    The following pair report describes the RAM rehearsal retrospectively.
    Its retired field cannot be used as a hardware reader completion.
    """
    if profile not in PAIR_PROFILES:
        raise ValueError('unexpected private pair profile')
    prefixes = ('pro121-private: begin', 'pro121-scan-end:', 'pro121-pair:',
                'pro121-private: phase=', 'pro121-gt: enter', 'pro121-retire: samples=',
                'pro121-cache: result=', 'pro121-cache: run=', 'pro121-held: begin ',
                'pro121-held: post=', 'pro121-held: result=')
    rows = [line for line in text.splitlines() if line.startswith(prefixes)]
    expected = ['pro121-private: begin unbound RAM']
    sizes = (1400, 1400, 1360)
    held = profile in ('held', 'pat')
    runs = [f'pro121-cache: run={run} pages={pages} leaves=1 sizes=4 nx=0 index=0 checks=1 wb=1 unique=1'
            for run, pages in enumerate(sizes * 2)] if profile != 'fourth' else []
    gt = ['pro121-gt: enter quiet=1',
          'pro121-retire: samples=2 reads=92 reason=0 complete=1 drift=0 open=255 '
          'retired=0 tlb_writes=0 sa_writes=0 grant=0']
    for point, phase in enumerate((3, 3 if held else 6)):
        expected.extend(runs)
        expected.append(f'pro121-scan-end: checkpoint={point} views=1 completed={point+1} phase={phase} ok=1')
    if held:
        expected += ['pro121-held: begin holds=6 loans=2 pages=8320 bound=0', *gt,
                     'pro121-held: post=1 passes=2 maps=4136 retained=0 drift=0 hits=0', *runs]
    expected += ['pro121-pair: ram_model=1 first=65536 second=69760 pages=4160 mapped=8320 '
                 'checked=8320 restored=8320 retired=1 gpu_writes=0 hardware_owner=0 flips=0',
                 'pro121-private: phase=6 reason=0 created=6 scans=2 verified=6 released=6 '
                 'fenced=1 bound=0 gpu_writes=0 ownership=ram-only']
    if profile in PASSIVE_PROFILES:
        expected.append('pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0')
    elif held:
        expected.append('pro121-held: result=1 points=5 returned=6 ring=1 sealed=1 bound=0 retire=0 grants=0')
    else:
        expected.extend(gt)
    if rows != expected:
        raise ValueError('unexpected slot coverage or retirement ordering')
    return [dict(slot=slot, pages=sum(sizes), image_pages=4000, padding_pages=160,
                 cpu_wb_runs=[3*slot+i for i in range(3)] if runs else [],
                 cpu_wb_checkpoints=3 if held else 2 if runs else 0,
                 real_bindings=0, device_readbacks=0, retirement_samples_while_held=2 if held else 0,
                 retirement_samples_after_release=2 if profile == 'fourth' else 0,
                 reader_completion_proven=False, device_visibility_proven=False)
            for slot in range(2)]


def audit(root):
    rows, queues = {}, []
    sessions, boots = set(), set()
    for profile, (release, _) in CAPTURES.items():
        session, boot, logs, receipt = archive(root, profile)
        if session in sessions or boot in boots:
            raise ValueError('repeated boot or session')
        sessions.add(session)
        boots.add(boot)
        if profile == 'fourth':
            evidence = desktop_evidence(logs['exit.log'].decode(), release)
        elif profile in PASSIVE_PROFILES:
            decode = {'cache': cache_evidence, 'publish': publish_evidence,
                      'select': select_evidence, 'balance': balance_evidence,
                      'paths': paths_evidence, 'hybrid': hybrid_evidence,
                      'damage': damage_evidence, 'shapes': shapes_evidence}[profile]
            evidence = decode(session, logs, release, receipt)
            evidence['peer_review'] = peer_evidence(logs['exit.log'].decode(), release)
        elif profile in ('held', 'pat'):
            evidence = held_evidence(session, logs, release, receipt, pat=profile == 'pat')
        elif profile == 'psr-dry':
            result = reader_replay(session, logs, release, irq=True, psr=True)
            evidence = dict(reader_profile_match=result['profile_match'], psr=result['psr'],
                            continuous_reader_exclusion_proven=False)
        else:
            q = review_logs(profile, session, release, boot, logs)
            queues.append(q)
            evidence = {k: q[k] for k in ('state', 'reservation', 'queue_samples', 'unproven',
                                         'open_obligations', 'readers_retired', 'grants',
                                         'route_gaps_us', 'firmware_excluded', 'peers_excluded')}
        if profile in PAIR_PROFILES:
            evidence['slot_coverage'] = slot_evidence(logs['exit.log'].decode(), profile)
        rows[profile] = dict(release=release, session=session, observation=evidence)
    compare(queues)  # Both inherited states, with each boot independently blocked.
    # No OR across sessions or observation points. The broker in the host
    # fixture supplies simulated rights only and cannot feed this review.
    return dict(observations=rows, decision='blocked', grants=0,
                pair_exclusion=dict(same_generation=False, firmware=False, engines=False,
                                    dma=False, readers=False, cache=False),
                missing=['device visibility', 'prior reader retirement', 'exclusive ownership'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archives', type=Path)
    try:
        print(json.dumps(audit(parser.parse_args().archives), indent=2))
    except (OSError, ValueError, KeyError, TypeError, StopIteration) as exc:
        parser.error(f'evidence incomplete, no admission ({exc})')
