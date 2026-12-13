/* Keep the CPU holes until both DMA providers have returned. The temporary
 * PT is in the peer-denied arena, beyond the independently hashed tables. */
_Static_assert(BACKING_VA == AIR_SPLIT_BACKING && PEER_DMA_VA == AIR_SPLIT_PEER &&
    EDP_VA == AIR_SPLIT_EDP && (PEER_UPPER_PTE & ~4095ull) == 0xffd000 &&
    INTEL_VTD_DRAIN_UNIT == 0xfed90000, "Air split scratch layout");

static bool peer_isolate_window(void *context)
{
    struct edp_adapter *a = &edp_session;
    struct edp_live_census *live = &peer_graphics.live;
    if (peer_graphics_admit(a) && live->guard_stage == 1 && peer_graphics.guard_epoch &&
        peer_identity_memory() && peer_fresh_loan_held() && peer_remap_baseline_unchanged())
        peer_switch_identity(a, *(struct intel_peer_dma_control_io *)context);

    /* Leave the guard live on uncertain return. The split then retains
     * the small leaves and the boot owner halts without starting USB. */
    if (peer_trial.retained || a->map_fault || trial_mapping_fault || a->backing.mapped ||
        edp_span_drain.retained || edp_span_drain.writer || edp_span_drain.alias ||
        (peer_trial.remap.writes && peer_trial.remap.state != INTEL_PEER_DMA_RESTORED) ||
        !peer_graphics_close(a)) {
        peer_trial.retained = true;
        return false;
    }
    return peer_trial.stage == PEER_IDENTITY_COMPLETE && peer_trial.switch_step == 5 &&
        live->guard_stage == 3 && peer_graphics.returned && peer_identity_memory();
}

static void peer_isolate_run(struct edp_adapter *a, struct intel_peer_dma_control_io remap)
{
    if (peer_trial.preflight || !peer_trial.identity_used ||
        peer_trial.identity_used >= PEER_IDENTITY_ARENA_PAGES || !peer_identity_memory() ||
        !peer_fresh_loan_held() || !peer_remap_baseline_unchanged() || a->mapped != 17 ||
        !peer_alias(PEER_VTD,true)) return;
    const uint64_t table = peer_trial.identity_arena + (PEER_IDENTITY_ARENA_PAGES-1)*4096ull;
    peer_split.passed = air_mailbox_split(&peer_split.report,a->backing.common.cr3,table,
        peer_trial.ram.ranges,peer_trial.ram.count,true,peer_isolate_window,&remap);
    peer_trial.retained |= peer_split.report.retained;
    if (!peer_split.passed && peer_trial.stage == PEER_IDENTITY_COMPLETE)
        peer_trial.stage = PEER_FINAL_DISPLAY;
}

static void peer_isolate_report(void)
{
    const struct air_split_report *r = &peer_split.report;
    console_printf("intel-peer-isolate: v=1 passed=%u step=%u table=%x original=%x restored=%x invlpg=%u neighbors=%u absent=%u returned=%u guard=%u epoch=%u authority=none\n",
        (uint64_t)peer_split.passed,(uint64_t)r->step,r->table,r->original,r->restored,
        (uint64_t)r->invalidations,(uint64_t)r->neighbors,(uint64_t)r->absent,(uint64_t)r->returned,
        (uint64_t)peer_graphics.live.guard_stage,peer_graphics.guard_epoch);
}
