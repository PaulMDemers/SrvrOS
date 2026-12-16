"""Host-only interpretation of a complete Haswell pilot receipt; no MMIO access."""
import argparse
import json
from pathlib import Path

from hardware_haswell_backing import backing_result
from haswell_backing_audit import fence_fields, unsigned


def display_mode(raw):
    raw = unsigned(raw, 32)
    if raw == 0xffffffff:
        raise ValueError('unavailable display register')
    field = (raw >> 13) & 3
    return dict(raw=raw, field=field, valid=field < 2,
                mode=('none', 'bit6-xor9-xor10', 'reserved', 'reserved')[field])


def access_class(offset):
    """Pinned Gen6/7 Linux forcewake model, NOT a register permission grant."""
    offset = unsigned(offset, 32)
    if offset == 0x4030:
        return 'render-forcewake-required; defer'
    if offset == 0x101000:
        return 'outside-render-forcewake-range; candidate-read-only'
    return 'not-audited'


def next_readout(offset, count):
    offset = unsigned(offset, 64)
    count = unsigned(count, 32)
    if offset % 4096 or not 1 <= count <= 1536 or offset + count * 4096 > 0x10000000:
        raise ValueError('pilot extent')
    # One additional TILECTL page per pass. Retain the existing ten-map ceiling;
    # layouts requiring three PTE pages must refuse this proposed extension.
    pages = ((offset // 4096 * 4 % 4096) + count * 4 + 4095) // 4096
    maps = 2 * (pages + 3)
    return dict(proposed_only=True, offset=0x101000, width_bytes=4,
                samples=2, proposed_maps=maps, existing_map_cap=10,
                fits_existing_map_cap=maps <= 10, pass_gap_limit_us=100000,
                pte_cap=1536, receipt_tail_bytes=65536,
                scope='Two raw CPU/aperture TILECTL observations, not full-path equivalence',
                gt_read_deferred=0x4030, upper_fence_reads_authorized=False,
                requires_new_adapter_codec_retention_and_VM_validation=True)


def prerequisites(observed, candidates):
    """Evidence ledger, not an admission API: sampled state cannot grant a pin."""
    version = observed.get('source_version', 1)
    cpu_observed = version >= 2
    model32_observed = version == 3
    # Only the captured surface vector is observed. A covering fence's larger
    # extent is neither an allocation size nor permission to inspect more PTEs.
    return dict(
        cpu_control_observed=cpu_observed,
        linux_model32_observed=model32_observed,
        gt_access=dict(offset=0x4030, access=access_class(0x4030),
                       read_authorized=False, forcewake_writes_authorized=False,
                       requires='Exact Haswell wake request/ack/thread-status ownership and bounded retirement'),
        lifetime=dict(
            observed_surface_bytes=observed['bytes'],
            candidate_fence_extents=[dict(index=c['index'], start=c['start'], end=c['end'])
                                     for c in candidates],
            fence_extent_is_allocation=False,
            extra_fence_bytes_owned=False,
            software_reservation_is_hardware_exclusion=False,
            backing_allocation_owned=False, ggtt_range_owned=False,
            fence_pinned=False, firmware_excluded=False,
            dma_translation_bound=False, cache_publication_bound=False,
            matched_scanout_completion=False, route_restore_bound=False),
        next_step=('audit-gt-access-and-allocation-lifetime' if model32_observed else
                   'validate-linux-model32-readout' if cpu_observed else
                   'validate-raw-cpu-control-readout'),
        new_native_test_authorized_by_report=False,
        ownership=False, hardware_authority=False)


def audit(text):
    observed = backing_result(text)
    if not observed or observed['status'] != 'OBSERVED':
        raise ValueError('complete matching pilot receipt required')
    samples = observed['samples']
    modes = [display_mode(s['endpoint']['disparb']) for s in samples]
    if modes[0] != modes[1]:
        raise ValueError('changed display field')
    start, end = observed['offset'], observed['offset'] + observed['bytes']
    rows = [fence_fields(raw) for raw in samples[0]['fences']]
    overlaps = [i for i, row in enumerate(rows)
                if row['valid'] and row['start'] < end and start < row['end']]
    candidates = [dict(index=i, start=rows[i]['start'], end=rows[i]['end'],
                       prm_pitch=rows[i]['prm_pitch'], linux_pitch=rows[i]['linux_pitch'],
                       pitch_models_agree=not rows[i]['pitch_discrepancy'],
                       bytes_outside_surface=rows[i]['end'] - rows[i]['start'] - observed['bytes'])
                  for i in observed.get('linux_model_fence_candidates',observed['lower_fence_candidates'])]
    addresses = samples[0]['address_candidates']
    consecutive = all(addresses[i] is not None and addresses[0] is not None and
                      addresses[i] == addresses[0] + 4096 * i for i in range(len(addresses)))
    return dict(status='HOST_AUDIT_ONLY', physical_acceptance=False,
                source_readout_completed=True, count=observed['count'],
                display=modes[0], cpu_aperture_swizzle='raw-only; unresolved' if observed.get('source_version',1)>=2 else 'unobserved', cpu_tilectl_raw=observed.get('tilectl_raw'), gt_swizzle='unobserved',
                full_path_equivalence=False,
                linux_inherited_tiled_policy=modes[0]['mode'] if modes[0]['valid'] else 'refuse-reserved',
                policy_is_not_hardware_consistency_proof=True,
                fence=dict(observed=len(rows), intel_documented=16, linux_exact_hsw_model=32,
                           upper_unobserved=len(rows)==16, reference_count_discrepancy_resolved=False,
                           overlaps=overlaps, candidates=candidates, uniqueness_proven=False),
                address_candidates_consecutive=consecutive,
                all_present=observed['all_present'], all_stolen_candidates=observed['all_stolen_candidates'],
                firmware_reserved=observed['stolen_range_reserved'],
                backing_bytes_read=0, ownership=False, pin=False, hardware_authority=False,
                prerequisites=prerequisites(observed, candidates),
                # Retain the original proposal only for receipts that actually
                # lack CPU control. Newer receipts must not request it again.
                next_readout=(next_readout(observed['offset'], observed['count'])
                              if observed.get('source_version', 1) == 1 else None))


def review_preflight(text):
    """Join one full v12 capture without promoting observations to grants."""
    from hardware_haswell_backing import (route_observation, ram_observation,
        copy_observation, flush_observation, gt_observation, opregion_observation)
    from haswell_layout_proposal import layout_proposal

    layout = layout_proposal(text)
    route = route_observation(text)
    ram = ram_observation(text)
    copy = copy_observation(text)
    timing = flush_observation(text)
    gt = gt_observation(text)
    fw = opregion_observation(text)
    fields = fw['fields']
    nonzero = [name for name,value in fields.items() if value]
    unobserved = [name for name,value in fields.items() if value is None]
    result = audit(text)
    result['preflight'] = dict(
        receipt_sha256=layout['receipt_sha256'],
        protected_ggtt=layout['protected_ggtt'],
        sole_sampled_path=route['sole_sampled_path'],
        external_reserved_pages=ram['tags']['reserved'],
        released_runs=copy['released'],
        copies=len(timing['samples_us']), crossed=timing['crossed'],
        max_copy_flush_us=timing['max_us'], period_us=timing['estimated_period_us'],
        gt_request=gt['request'], gt_ack=gt['ack'],
        firmware_nonzero=nonzero, firmware_unobserved=unobserved,
        sampled_fields_all_zero=gt['both_zero'] and not nonzero and not unobserved,
        engine_state_observed=False, live_flip_observed=False)
    return result


def review_wake(text):
    """Bind observed ring extents to the same boot's GGTT. Never grant a loan."""
    from hardware_haswell_backing import wake_observation, physical_observation
    result = review_preflight(text)
    wake = wake_observation(text)
    physical = physical_observation(text)
    if not physical['reconstructed']:
        raise ValueError('incomplete GGTT')
    pre = result['preflight']
    pre.update(engine_state_observed=True, live_flip_observed=bool(wake["flips"]), wake=wake)
    result['gt_swizzle'] = dict(arb_mode=wake['arb_mode'], bit5=wake['arb_bit5'])
    pre['enabled_ranges'] = []
    pre['parser_retired'] = False
    for ring in wake['rings']:
        if not ring['enabled']:
            continue
        # Gen7 RING_CTL_SIZE stores the queue size minus one page.
        start = ring['start']
        size = (ring['ctl'] & 0x1ff000) + 4096
        end = start + size
        if (start % 4096 or end > 1 << 31 or ring['tail'] & ~0x1ffff8 or ring['head'] & 3
                or ring['tail'] >= size or (ring['head'] & 0x1ffffc) >= size):
            raise ValueError('invalid enabled ring geometry')
        pages = []
        for first, stop, raw, step in physical['spans']:
            for i in range(max(first, start // 4096), min(stop, end // 4096)):
                word = raw + (i-first)*step
                if not word & 1:
                    raise ValueError('unmapped command page')
                pages.append((word & 0xfffff000) | ((word & 0x7f0) << 28))
        if len(pages) != size // 4096:
            raise ValueError('incomplete command range')
        pre['enabled_ranges'].append(dict(
            engine=ring['base'], ggtt=[start,end], address_candidates=pages,
            equal_offsets=ring['equal_offsets'], distinct=len(set(pages)) == len(pages),
            inside_stolen_prefix=end <= physical['linear_pages'] * 4096,
            overlaps_fence=start < pre['protected_ggtt'][1],
            overlaps_slots=[start < slot + 1184*4096 and end > slot
                            for slot in (320 << 20, 328 << 20)]))
    result['prerequisites']['next_step'] = 'check-enabled-engine-parser-and-dma-lifetime'
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exit-log', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--preflight', action='store_true',
                        help='Require complete paired GT and OpRegion evidence')
    parser.add_argument('--wake', action='store_true',
                        help='Also bind temporary wake and command queue ranges')
    args = parser.parse_args()
    result = (review_wake if args.wake else review_preflight if args.preflight else audit)(args.exit_log.read_text())
    args.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))
