/* System-memory evidence only. Ordered reads of the candidate GGTT
 * slots detect mapping drift but cannot drain other requesters' BAR writes. */
_Static_assert(PEER_UPPER_PTE == 0xffd000 &&
    PEER_UPPER_PTE + BDW_EDP_BACKING_PAGES * 8 <= 0x1000000, "Air upper GGTT");

static bool peer_upper_held(struct edp_adapter *a, uint16_t held)
{
    const uint64_t pages[] = {0xc0ffd000,0xc0ffe000,0xc0fff000};
    return peer_memory.pins == 3 && peer_surface_guard(a, held) &&
        vmm_reserved_guard_readonly_registers_held(&peer_graphics.live.cpu_guard,
            a->backing.common.cr3,pages,3);
}

static bool peer_upper_sample(struct edp_adapter *a, uint16_t held, unsigned phase)
{
    if (phase >= 3 || phase != peer_memory.passes || (phase && !peer_memory.complete) ||
        peer_trial.fresh_matches != BDW_EDP_BACKING_PAGES || backing.pte[0] != 0x8c001001ull)
        return false;
    for (unsigned i = 0; i < BDW_EDP_BACKING_PAGES; ++i) {
        if (!(i % 128) && !peer_upper_held(a, held)) return false;
        if (!peer_pair_matches(a,PEER_UPPER_PTE + i * 8u,backing.pte[0])) return false;
    }
    if (!peer_upper_held(a, held)) return false;
    peer_memory.matches += BDW_EDP_BACKING_PAGES;
    ++peer_memory.passes;
    return true;
}

static bool peer_memory_drain(struct edp_adapter *a, uint16_t held)
{
    struct intel_peer_dma_control *owner = &peer_trial.remap;
    if (peer_memory.begin || peer_memory.passes != 1 || peer_graphics.cold_samples != 1 ||
        !peer_upper_held(a,held) || !peer_identity_memory() || !peer_fenced_held(held) ||
        owner->writes != 6 || owner->root != peer_trial.identity_arena) return false;
    peer_memory.begin = now(NULL);
    if (!peer_memory.begin || peer_memory.begin < peer_graphics.cold[0].end) return false;
    peer_memory.monitoring = true;
    bool ok = intel_peer_dma_drain_memory(owner,peer_trial.identity_irta[0]);
    peer_memory.monitoring = false;
    if (!ok || !peer_memory.checks || owner->writes != 7 ||
        !peer_remap_read(&peer_trial,0x10c,&peer_memory.ack) || peer_memory.ack != 0x12030000 ||
        !peer_upper_held(a,held)) return false;
    peer_memory.end = now(NULL);
    peer_memory.complete = peer_memory.end > peer_memory.begin && peer_memory.end >= owner->last &&
        peer_memory.end < edp_span_drain.frame_deadline &&
        peer_memory.end - edp_span_drain.begin < EDP_SPAN_PCI_LIMIT_US;
    return peer_memory.complete;
}

static void peer_memory_report(void)
{
    console_printf("intel-peer-memory: v=1 complete=%u begin=%u end=%u ack=%x checks=%u pins=%u passes=%u matches=%u destination=0 engines=0 l3=0 authority=none\n",
        (uint64_t)peer_memory.complete,peer_memory.begin,peer_memory.end,(uint64_t)peer_memory.ack,
        (uint64_t)peer_memory.checks,(uint64_t)peer_memory.pins,(uint64_t)peer_memory.passes,
        (uint64_t)peer_memory.matches);
}
