/* First Air split qualification. Never enable the prepared DMA root.
 * Borrow only the unused last page of its pinned, WB-checked arena. */
#include <srvros/air_mailbox_split.h>
static struct {
    struct air_split_report report;
    bool selected, isolate, passed;
} peer_split;

static bool peer_split_guard(void *context)
{
    struct edp_adapter *a = context;
    struct edp_live_census *live = &peer_graphics.live;
    if (!peer_display_held() || !peer_mailbox_route() || !edp_live_guard_step(a,live)) return false;
    peer_graphics.guard_epoch = live->cpu_guard.epoch;
    bool ok = edp_requester_ports_held(a,live) && peer_fresh_loan_held() &&
        peer_proxy_endpoint() && peer_mailbox_route() && peer_display_held();
    if (!edp_live_guard_step(a,live) || !edp_live_guard_step(a,live)) return false;
    return ok && live->guard_stage == 3 && peer_mailbox_route() && peer_display_held();
}

static bool peer_split_run(struct edp_adapter *a)
{
    if (!peer_trial.preflight || !peer_trial.identity_used ||
        peer_trial.identity_used >= PEER_IDENTITY_ARENA_PAGES || !peer_identity_memory() ||
        !peer_remap_baseline_unchanged() || !peer_fresh_loan_held() ||
        !edp_read(a,0x42014,&peer_graphics.strap) || peer_graphics.strap != peer_proxy.strap)
        return false;
    uint64_t table = peer_trial.identity_arena + (PEER_IDENTITY_ARENA_PAGES-1)*4096ull;
    bool ok = air_mailbox_split(&peer_split.report,a->backing.common.cr3,table,
        peer_trial.ram.ranges,peer_trial.ram.count,false,peer_split_guard,a);
    peer_trial.retained |= peer_split.report.retained;
    return ok && peer_identity_memory() && peer_remap_baseline_unchanged();
}

static int peer_split_result(void)
{
    const struct air_split_report *r = &peer_split.report;
    bool done = peer_split.passed && !peer_trial.retained && peer_trial.released &&
        peer_trial.identity_released && peer_trial.fresh_returned && peer_graphics.returned &&
        !peer_trial.switch_step && !peer_trial.pci.writes && !peer_trial.remap.writes;
    console_printf("intel-peer-split: v=1 done=%u retained=%u step=%u table=%x original=%x restored=%x invlpg=%u neighbors=%u absent=%u returned=%u guard=%u epoch=%u reason=%u nvs=%u routes=%u stable=%u wireless=%u before=%x after=%x arena=%x private=%x pages=%u digest=%x released=%u pci=%u remap=%u switch=%u ggtt=0 authority=none\n",
        (uint64_t)done,(uint64_t)peer_trial.retained,(uint64_t)r->step,r->table,r->original,r->restored,
        (uint64_t)r->invalidations,(uint64_t)r->neighbors,(uint64_t)r->absent,(uint64_t)r->returned,
        (uint64_t)peer_graphics.live.guard_stage,peer_graphics.guard_epoch,(uint64_t)peer_graphics.live.guard_reason,
        (uint64_t)peer_mailbox.nvs,(uint64_t)peer_mailbox.checks,(uint64_t)peer_mailbox.stable,
        (uint64_t)peer_proxy.samples,peer_trial.before,peer_trial.after,peer_trial.identity_arena,
        peer_trial.identity_private,(uint64_t)peer_trial.identity_used,peer_trial.identity_digest,
        (uint64_t)peer_trial.released,(uint64_t)peer_trial.pci.writes,(uint64_t)peer_trial.remap.writes,
        (uint64_t)peer_trial.switch_step);
    return peer_trial.retained ? -1 : done;
}
