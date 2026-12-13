/* Check both sides of the drains against the firmware layout, word for
 * word. This detects routes to either candidate, not pending transactions. */
#define PEER_ROUTE_COUNT (EDP_GPU_GGTT_BYTES / 8u)
#define PEER_ROUTE_PREFIX 16383u
#define PEER_ROUTE_FIRST 0x8c001001ull
#define PEER_ROUTE_HASH 0xc9a9606e1812d325ull
_Static_assert(PEER_ROUTE_COUNT == 1048576 && EDP_CENSUS_END == 65536 &&
    BDW_EDP_FENCED_SLOT + BDW_EDP_BACKING_PAGES <= PEER_ROUTE_PREFIX &&
    PEER_UPPER_FIRST >= EDP_CENSUS_END, "Air route bounds");

static struct {
    bool selected;
    unsigned samples, matches[2], pinned, mismatch, phase;
    uint64_t actual, hash;
    struct edp_dark_census walk;
} peer_route;

static bool peer_route_match(unsigned phase, unsigned index, uint64_t value)
{
    if (phase > 1 || index >= PEER_ROUTE_COUNT || peer_route.mismatch ||
        peer_route.matches[phase] != index) return false;
    uint64_t expected = PEER_ROUTE_FIRST + (index < PEER_ROUTE_PREFIX ? index * 4096ull : 0);
    if (value != expected) {
        peer_route.phase = phase;
        peer_route.mismatch = index + 1;
        peer_route.actual = value;
        return false;
    }
    ++peer_route.matches[phase];
    return true;
}

static bool peer_route_decode(struct edp_adapter *a)
{
    const struct pci_device *host = pci_device_at(0), *gpu = a->backing.common.gpu;
    if (!host || host->bus || host->device || host->function ||
        pci_read_config32(host,0) != 0x16048086 || pci_read_config32(host,0x50) != 0x2c1 ||
        pci_read_config32(host,0xb0) != 0x8c000001 || pci_read_config32(host,0xb4) != 0x8b800001 ||
        pci_read_config32(host,0xbc) != 0x90000001 || pci_read_config32(gpu,0x50) != 0x2c1 ||
        pci_read_config32(gpu,0x5c) != 0x8c000001 || !peer_display_bars_match(a)) return false;
    ++peer_route.samples;
    return true;
}

static bool peer_route_held(void *context)
{
    struct edp_adapter *a = context;
    const struct edp_live_census *live = &peer_graphics.live;
    const uint64_t at = now(NULL);
    if (at < peer_route.walk.end || at >= peer_trial.scanout_limit ||
        live->guard_stage != 1 || !peer_graphics.guard_epoch ||
        live->cpu_guard.epoch != peer_graphics.guard_epoch || peer_trial.switch_step != 3 ||
        !peer_active_root_held() || !peer_fresh_loan_held() ||
        !edp_live_census_owner(a,peer_trial.scanout.command) || !peer_display_bars_match(a)) return false;
    peer_route.walk.end = at;
    return true;
}

static bool peer_route_read(void *context, uint32_t index, uint64_t *pte)
{
    struct edp_adapter *a = context;
    struct edp_dark_census *w = &peer_route.walk;
    if (!(index & 31u) && now(NULL) >= peer_trial.scanout_limit) return false;
    const uint32_t off = 0x800000u + index * 8u;
    const uint32_t page = off & ~4095u;
    /* Seven GGTT pages plus the optional RCS leaf are still pinned by the guard. Never create a
     * duplicate alias. Retire the preceding scratch leaf at each boundary. */
    if ((page >= 0x808000 && page <= 0x80b000) || page >= 0xffd000 ||
        (peer_rcs.selected && page == PEER_RENDER_PTE)) {
        if (!(index & 511u)) {
            const uint64_t physical = result.mmio_base + page;
            if (!edp_lower_census_retire(a,w) ||
                !vmm_reserved_guard_readonly_registers_held(&peer_graphics.live.cpu_guard,
                    a->backing.common.cr3,&physical,1)) return false;
            ++peer_route.pinned;
        }
        uint32_t hi, lo, again;
        if (!edp_read(a,off+4,&hi) || !edp_read(a,off,&lo) || !edp_read(a,off+4,&again) ||
            hi != again) return false;
        *pte = ((uint64_t)hi << 32) | lo;
        ++w->entries;
    } else if (!edp_lower_census_read(a,w,index,pte)) return false;
    if (!peer_route_match(1,index,*pte)) return false;
    peer_route.hash = (peer_route.hash ^ *pte) * 1099511628211ull;
    return true;
}

static bool peer_route_close(struct edp_adapter *a)
{
    struct edp_dark_census *w = &peer_route.walk;
    if (w->begin || !peer_memory.complete || peer_memory.passes != 3 ||
        peer_trial.scanout_hash != PEER_ROUTE_HASH || peer_route.matches[0] != PEER_ROUTE_COUNT ||
        !peer_identity_memory() || !peer_route_decode(a) || !peer_fenced_geometry(a)) return false;
    w->begin = w->end = now(NULL);
    peer_route.hash = 14695981039346656037ull;
    bool ok = w->begin >= edp_span_drain.end &&
        intel_bdw_ggtt_table_clear(EDP_GPU_GGTT_BYTES,peer_trial.identity_private,
            peer_private_pages(),a,peer_route_held,peer_route_read);
    if (!edp_lower_census_retire(a,w)) return false;
    w->complete = ok && w->entries == PEER_ROUTE_COUNT && peer_route.matches[1] == w->entries &&
        w->maps == 2041u-peer_rcs.selected && w->retired == w->maps &&
        peer_route.pinned == 7u+peer_rcs.selected &&
        peer_route.hash == PEER_ROUTE_HASH && peer_fenced_geometry(a) &&
        peer_route_decode(a) && peer_route.samples == 6 && peer_route_held(a) && w->end > w->begin;
    return w->complete;
}

static void peer_route_report(void)
{
    const struct edp_dark_census *w = &peer_route.walk;
    console_printf("intel-peer-route: v=1 complete=%u samples=%u first=%u second=%u begin=%u end=%u maps=%u retired=%u pinned=%u hash=%x phase=%u mismatch=%u actual=%x posted=0 authority=none\n",
        (uint64_t)w->complete,(uint64_t)peer_route.samples,(uint64_t)peer_route.matches[0],
        (uint64_t)peer_route.matches[1],w->begin,w->end,(uint64_t)w->maps,(uint64_t)w->retired,
        (uint64_t)peer_route.pinned,peer_route.hash,(uint64_t)peer_route.phase,
        (uint64_t)peer_route.mismatch,peer_route.actual);
}
