/* BACKING_VA belongs to the graphics remapper during this window.
 * Use only the separately admitted read-only aliases. */
#define PEER_TILE_PTE (0x800000u + BDW_EDP_FENCED_SLOT * 8u)
_Static_assert((PEER_TILE_PTE & ~4095u) == 0x808000u &&
    ((PEER_TILE_PTE + BDW_EDP_BACKING_PAGES * 8u - 1) & ~4095u) == 0x80b000u,
    "Air alternate PTE pages");

static bool peer_pair_matches(struct edp_adapter *a, uint32_t offset, uint64_t expected)
{
    uint32_t hi, lo, again;
    return edp_read(a, offset + 4, &hi) && edp_read(a, offset, &lo) &&
        edp_read(a, offset + 4, &again) && hi == again && (((uint64_t)hi << 32) | lo) == expected;
}

static bool peer_fenced_geometry(struct edp_adapter *a)
{
    const struct intel_bdw_ggtt_span *t = &peer_trial.tiled;
    if (!peer_trial.tiled_verified || t->first != BDW_EDP_FENCED_SLOT ||
        t->physical != 0x8d081000ull || t->pages != BDW_EDP_BACKING_PAGES ||
        t->matches != t->pages || t->aliases || backing.pte[0] != 0x8c001001ull) return false;
    for (unsigned i = 0; i < INTEL_BACKING_FENCES; ++i) {
        uint64_t expected = i ? 0 : UINT64_C(0x021ff02f00000001);
        if (backing.sample[1].fence[i] != expected ||
            !peer_pair_matches(a, 0x100000u + i * 8u, expected)) return false;
    }
    return true;
}

static bool peer_fenced_held(uint16_t held)
{
    if (held != 2 || !edp_span_pci_owner(&edp_span_drain, held)) return false;
    const uint64_t at = now(NULL);
    return at >= edp_span_drain.begin && at - edp_span_drain.begin < EDP_SPAN_PCI_LIMIT_US &&
        at < edp_span_drain.frame_deadline;
}

static bool peer_fenced_sample(struct edp_adapter *a, uint16_t held)
{
    if (!peer_fenced_held(held) || !peer_fenced_geometry(a)) return false;
    for (unsigned i = 0; i < BDW_EDP_BACKING_PAGES; ++i) {
        if (!(i % 128) && !peer_fenced_held(held)) return false;
        if (!peer_pair_matches(a, PEER_TILE_PTE + i * 8u,
                peer_trial.tiled.physical + i * 4096ull + 1)) return false;
    }
    return peer_fenced_geometry(a) && peer_fenced_held(held);
}
