/* Slot zero is the actual admission refusal. Independent whole-root scans
 * follow before and after diagnostic MMIO alias retirement. Never use a
 * scan, even an empty one, to retry or override the original refusal. */
static struct {
    struct vmm_unmapped_detail leaf;
    unsigned hits;
    bool valid;
} peer_conflict[1 + 2 * AIR_OPREGION_PAGES];

static void peer_conflict_scan(struct edp_adapter *a, unsigned phase)
{
    if (!peer_graphics.live.guard_mailbox || phase > 1 ||
        peer_guard_conflict.walk.reason != VMM_ALIAS_PRESENT ||
        peer_graphics.live.guard_stage || peer_trial.stage != PEER_ROOT ||
        peer_trial.switch_step || peer_trial.remap.writes || peer_trial.pci.writes) return;
    peer_conflict[0].leaf = peer_guard_conflict;
    peer_conflict[0].valid = true;
    for (unsigned i = 0; i < AIR_OPREGION_PAGES; ++i) {
        unsigned slot = 1 + phase * AIR_OPREGION_PAGES + i;
        struct vmm_unmapped_detail leaf = {0};
        unsigned hits;
        if (!peer_display_held() || !vmm_diagnostic_page_aliases(a->backing.common.cr3,
                AIR_OPREGION_START + i * 4096u, 39, peer_trial.ram.ranges, peer_trial.ram.count,
                &hits, &leaf) || !peer_display_held()) return;
        peer_conflict[slot].leaf = leaf;
        peer_conflict[slot].hits = hits;
        peer_conflict[slot].valid = true;
    }
}

static void peer_conflict_report(void)
{
    if (!peer_conflict[0].valid) return;
    for (unsigned i = 0; i < 1 + 2 * AIR_OPREGION_PAGES; ++i) {
        const struct vmm_unmapped_detail *d = &peer_conflict[i].leaf;
        console_printf("intel-peer-alias: v=1 slot=%u valid=%u hits=%u level=%u va=%x pa=%x bytes=%u entry=%x rw=%u user=%u nx=%u authority=none\n",
            (uint64_t)i, (uint64_t)peer_conflict[i].valid, (uint64_t)peer_conflict[i].hits,
            (uint64_t)d->walk.level, d->virtual_base, d->physical, d->bytes, d->entry,
            (uint64_t)d->writable, (uint64_t)d->user, (uint64_t)d->no_execute);
    }
}
