"""Replay the Pro's graphics-only isolation proposal without hardware access."""
import argparse
import json
from pathlib import Path

from bcm43602_inventory import inventory
from intel_display_capture import pro121_session
from pro121_exclusion import audit, receipt

PAGE = 4096
APERTURE = 65536
PRIVATE = (65536, 69760)


def destination_ranges(psr, init, choices, span):
    """Hypothetical 1 MiB PLMR coverage, relative to the aligned stolen base."""
    if (psr['run_stolen_pages'] != [8705, 16128] or
            psr['span_stolen_pages'] != [8705, 12865] or
            init['reserved_stolen_pages'] != [16112, 16128]):
        raise ValueError('unexpected stolen memory layout')
    granule = (1 << 20) // PAGE
    run, limit = psr['run_stolen_pages']
    ring, end = init['reserved_stolen_pages']
    offset = run - choices[0]
    sizes = {}
    outside, collisions = [], []
    for gpu in choices:
        first = gpu + offset
        last = first + span
        if not run <= first < last <= ring:
            raise ValueError('candidate outside unreserved backing')
        lo = first // granule * granule
        hi = (last + granule - 1) // granule * granule
        size = (hi - lo) // granule
        sizes[size] = sizes.get(size, 0) + 1
        if lo < run or hi > limit:
            outside.append(gpu)
        if lo < end and ring < hi:
            collisions.append(gpu)
        if gpu == choices[0]:
            selected = dict(stolen_pages=[lo, hi], extra_before=first-lo,
                            extra_after=hi-last)
    return dict(selected=selected, sizes_mib=sizes, exceeds_run_at_gpu=outside,
                covers_ring_at_gpu=collisions, peer_only_pmr=False,
                native_protection_allowed=False)


def analyze(display, exclusion, dma):
    """Accept only the archived geometry. Report possible routes, never authority."""
    peers = exclusion['peers']
    config = exclusion['peer_config']
    init = display['initialization']
    samples = dma['audit']['inherited']['ahci']['samples']
    if (peers['unit'] != '0xfed91000' or peers['translation'] or
            len(dma['requesters']['functions']) != 26 or
            len(peers['bridges']) != 11 or len(peers['other_functions']) != 12 or
            config['changed'] or config['command_changes'] or
            dma['ssd']['pinned_pages'] != 2 or not samples or
            not all(s['list_running'] and s['receive_running'] for s in samples)):
        raise ValueError('peer or SSD baseline changed')
    if (not exclusion['software_sealed'] or exclusion['native_retirement_allowed'] or
            init['state'] != exclusion['state'] or
            init['state'] not in ('preserve_disabled', 'preserve_firmware') or
            init['firmware_excluded'] or init['peers_excluded'] or
            init['mapping_allowed'] or init['retirement_allowed']):
        raise ValueError('unexpected submission policy')

    fb, = display['rows']['framebuffer']
    base = fb['physical']
    ids = display['rows']['identity']
    if (base != 0xb0000000 or len(ids) != 2 or
            any((i['bar3'] << 32 | (i['bar2'] & ~15)) != base or
                i['command'] != 7 for i in ids)):
        raise ValueError('unexpected GMADR decode')
    fence = display['fence_observation']
    layout = display['inherited_layout']
    psr = display['psr_observation']
    shared = display['shared_page']
    span = fence['span_pages']
    start, limit = psr['run_gpu_pages']
    ring, end = init['reserved_gpu_pages']
    if (fence['windows'] != {0: dict(first=0, end=8704, pitch=10240, y=0)} or
            layout['tiling'] != 'X' or layout['required_translations'] != 4128 or
            span != 4160 or (start, limit) != (8704, 16127) or
            psr['span_gpu_pages'] != [start, start + span] or
            (ring, end) != (16111, limit) or init['protected_bytes'] != (end-ring)*PAGE):
        raise ValueError('unexpected fence, spare run or blitter reservation')
    if (shared['aperture_ranges'] != [[0, 1], [16383, APERTURE]] or
            not shared['guard_match'] or shared['reuse_allowed'] or
            shared['total_references'] != fence['entries'] - APERTURE + shared['aperture_matches']):
        raise ValueError('unexpected shared-page aliases')

    def linear(lo, hi):
        if not start <= lo < hi <= APERTURE:
            raise ValueError('range outside linear GMADR')
        return [hex(base + p*PAGE) for p in (lo, hi)]

    # Count overlapping alternatives, not simultaneous allocations.
    choices = range(start, ring - span + 1, 64)
    for first in choices:
        linear(first, first + span)
    aliases = shared['aperture_ranges'][1]
    private = [[p, p + span] for p in PRIVATE]
    if any(lo < APERTURE or hi > fence['entries'] - 1 for lo, hi in private):
        raise ValueError('private proposal overlaps aperture or guard')
    # The Air desktop exchanges translations at these GPU offsets. Compare
    # spacing only. These slots are aliases on the Pro, never allocations.
    air_pitch = (0x10800000 - 0x10200000) // PAGE
    available = ring - start
    minimum = layout['required_translations']
    # Keep the second start aligned even if its final 32 padding pages
    # could be dropped. Never shrink the 128-translation fetch tail.
    second = (start + minimum + 63) & ~63
    comparison = dict(air_slot_pitch_pages=air_pitch,
                      air71_margin_pages=air_pitch - (11*96 + 128),
                      air72_margin_pages=air_pitch - (12*113 + 128),
                      pro_overlap_at_air_pitch_pages=span - air_pitch,
                      external_pages=available, external_surfaces=available // span,
                      minimum_pair_shortfall_pages=second + minimum - ring,
                      original_required_for_rotation=available // span == 1,
                      existing_flip_allowed=False)
    return dict(destination_ranges=destination_ranges(psr, init, choices, span),
                existing_mappings=comparison, session=exclusion['session'], release=exclusion['release'], state=init['state'],
                shared_unit=peers['unit'], shared_masters=len(peers['other_functions']),
                enabled_bridges=len(peers['bridges']),
                possible_linear_writes=dict(first_image_page_aliases=linear(*aliases),
                                            spare=linear(start, start + span),
                                            protected_blitter=linear(ring, end)),
                linear_alias_pages=aliases[1] - aliases[0],
                linear_spare_choices=len(choices), last_start_page=choices[-1],
                two_surface_shortfall_pages=2*span - (ring - start),
                private_gpu_pages=private, private_ram_peer_exclusion_proven=False,
                prior_peer_writes_drained=False, graphics_only_sufficient=False,
                native_vtd_allowed=False, mapping_allowed=False, native_retirement_allowed=False)


def replay(folder, release):
    exclusion = audit(folder, release, require_peers=True)
    text = receipt(folder, release)
    display = pro121_session(text, release, require_init=True, require_port=True)
    return analyze(display, exclusion, inventory(text, release, require_pins=True))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(replay(args.session, args.release), indent=2))
