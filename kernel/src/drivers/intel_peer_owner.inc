#include "intel_peer_watch.inc"

/* This runs synchronously in the last PCI-held observation. Nothing here
 * can restore PCI, change a GPU translation or hand out a hardware writer. */
static bool peer_render_pinned(struct edp_adapter *a)
{
    return a==&edp_session && a->read_only && a->mapped==30 &&
        a->mmio_pages[29]==PEER_RENDER_PTE && result.mmio_base==0xc0000000 &&
        peer_rcs.table_pinned && peer_rcs_held() &&
        vmm_reserved_guard_readonly_alias_held(&peer_graphics.live.cpu_guard,
            a->backing.common.cr3,0xc0880000,EDP_VA+29*4096ull);
}

static bool peer_owner_sample(void *ctx, struct bdw_frame_binding *out)
{
    struct edp_adapter *a = ctx;
    struct edp_span_drain *d = &edp_span_drain;
    const struct intel_vtd_drain *g = &d->result;
    const struct intel_peer_dma_control *p = &peer_trial.remap;
    if (a != &edp_session || d->adapter != a || d->live != &peer_graphics.live ||
        d->loan != &peer_graphics.loan || d->held_command != 2 || d->writes != 1 ||
        !d->begin || d->end || d->retained || d->retired || !d->writer || !d->alias ||
        d->begin > UINT64_MAX-EDP_SPAN_PCI_LIMIT_US || !peer_bar_protected() ||
        !peer_trial.scanout.complete || peer_trial.switch_step != 3 || peer_bar.passes != 1 ||
        peer_bar.reads != 3 || peer_bar.fault || peer_trial.tree_checks != 2 ||
        peer_graphics.cold_samples != 3 || peer_graphics.routes != 6 || peer_graphics.blockers ||
        peer_graphics.live.guard_stage != 1 || !peer_memory.complete || peer_memory.passes != 3 ||
        peer_memory.ack != 0x12030000 || p->self != p || p->state != INTEL_PEER_DMA_ACTIVE ||
        p->writes != (peer_rcs.drained ? 8u : 7u) || p->root != peer_trial.identity_arena || p->root != peer_trial.identity_active_root ||
        g->object != g || !g->complete || g->retained || g->busy || g->reason ||
        g->p.state != VTD_DRAIN_COMPLETE || g->p.writes != 1 || g->p.uncertain ||
        g->p.final != 0x1203000000000000ull || g->p.begin < peer_memory.end ||
        g->end <= g->p.begin || g->end > peer_graphics.cold[1].begin ||
        !edp_span_drain_guard(d,&d->source) || !peer_upper_held(a,2) ||
        !peer_frames_tagged(peer_trial.identity_private,peer_private_pages(),PMM_FRAME_DMA) ||
        (peer_rcs.selected && !peer_render_pinned(a)) || !peer_watch_live(a))
        return false;
    /* Reserve five milliseconds of the existing hold for PCI restoration. */
    uint64_t limit = d->begin + EDP_SPAN_PCI_LIMIT_US - 5000;
    if (limit > d->frame_deadline) limit = d->frame_deadline;
    if (limit > peer_trial.scanout_limit) limit = peer_trial.scanout_limit;
    *out = (struct bdw_frame_binding){
        .display=a->lease.epoch, .guard=peer_graphics.guard_epoch, .cpu_root=a->backing.common.cr3,
        .dma_root=p->root, .upper=peer_trial.fresh_loan.serial, .lower=d->loan->serial,
        .image=peer_trial.identity_private, .pci_begin=d->begin, .peer_end=peer_memory.end,
        .graphics_end=g->end, .deadline=limit,
    };
    return true;
}

static bool peer_render_guard(void *ctx)
{
    struct bdw_frame_owner *o=ctx;
    return o==&peer_owner && o->parent==&edp_session &&
        o->binding.upper==peer_rcs.upper_serial && bdw_frame_held(o,o->phase);
}

static bool peer_render_match(void *ctx,uint32_t offset,uint64_t expected)
{
    return ctx==&peer_owner && offset>=PEER_RENDER_PTE &&
        offset<PEER_RENDER_PTE+8*BDW_RENDER_PAGES && !(offset&7) &&
        peer_pair_matches(&edp_session,offset,expected);
}

static bool peer_render_inspect(struct bdw_frame_owner *o)
{
    return !peer_rcs.selected || peer_rcs_inspect(o->phase-BDW_FRAME_ADMIT,o,
        peer_render_guard,peer_render_match);
}

static bool peer_owner_boundary(struct bdw_frame_owner *o)
{
    const uint64_t image = o->binding.image;
    const struct vmm_alias_span span = {(uint64_t)pmm_phys_to_virt(image),image,peer_private_pages()};
    struct x86_cache_snapshot cache;
    struct vmm_alias_inventory inv;
    return o == &peer_owner && peer_identity_memory() &&
        peer_check_tree(pmm_phys_to_virt(o->binding.dma_root),o->binding.dma_root,
            peer_trial.identity_used,image) &&
        peer_fenced_geometry(o->parent) && intel_cache_probe_context(&cache) &&
        peer_identity_alias(&cache,&span) &&
        vmm_diagnostic_unique_kernel_aliases(o->binding.cpu_root,&span,1,39,
            peer_trial.ram.ranges,peer_trial.ram.count,&inv,NULL) &&
        peer_watch_close(o) && peer_render_inspect(o) && bdw_frame_held(o,o->phase);
}

static bool peer_owner_drawing(void *ctx)
{
    return ctx == &peer_owner && bdw_frame_held(ctx,BDW_FRAME_DRAW);
}

static bool peer_owner_flush(void *ctx, void *address, uint32_t bytes)
{
    return peer_owner_drawing(ctx) && peer_frame_flush_range(address,bytes) && peer_owner_drawing(ctx);
}

/* The first memory drain precedes graphics invalidation. Close the
 * system-memory window again inside the verified draw lease. */
static bool peer_owner_commands(struct bdw_frame_owner *o)
{
    struct intel_peer_dma_control *p = &peer_trial.remap;
    if (peer_rcs.begin || !peer_owner_drawing(o) || p->writes != 7 ||
        !peer_identity_memory() || !peer_owner_drawing(o)) return false;
    peer_rcs.begin = o->last;
    unsigned before = peer_memory.checks;
    peer_memory.monitoring = true;
    bool ok = intel_peer_dma_drain_commands(p,peer_trial.identity_irta[0]);
    peer_memory.monitoring = false;
    peer_rcs.checks = peer_memory.checks - before;
    if (!ok || !peer_rcs.checks || p->writes != 8 || p->first < peer_rcs.begin ||
        p->last <= p->first || p->last >= o->binding.deadline) return false;
    peer_rcs.end = p->last;
    peer_rcs.drained = true;
    const uint64_t dma = o->binding.image + BDW_PRIVATE_PAGES*4096ull;
    return peer_owner_drawing(o) && peer_rcs_stage(o,pmm_phys_to_virt(dma),dma,
        peer_owner_drawing,peer_flush_lines) && peer_render_inspect(o);
}

static bool peer_owner_draw(struct bdw_frame_owner *o)
{
    if (!peer_owner_drawing(o)) return false;
    if (peer_rcs.selected && !peer_owner_commands(o)) return false;
    peer_trial.frame_begin = o->last;
    if (!intel_bdw_private_frame(&peer_trial.frame,peer_frame_stage,pmm_phys_to_virt(o->binding.image),
            BDW_PRIVATE_PAGES*4096ull,o,peer_owner_drawing,peer_owner_flush) ||
        !peer_owner_drawing(o) || o->last <= peer_trial.frame_begin) return false;
    peer_trial.frame_end = o->last;
    peer_trial.frame_verified = true;
    return true;
}

static bool peer_owner_planning(void *ctx)
{
    return ctx == &peer_owner && (!peer_rcs.selected || (peer_rcs_held() &&
        peer_rcs.config.physical==peer_owner.binding.image+BDW_PRIVATE_PAGES*4096ull &&
        peer_rcs.base==pmm_phys_to_virt(peer_rcs.config.physical))) && bdw_frame_held(ctx,BDW_FRAME_PLAN);
}

static bool peer_owner_plan(struct bdw_frame_owner *o)
{
    const uint64_t dma = o->binding.image + BDW_PRIVATE_PAGES*4096ull;
    if (!peer_trial.frame_verified || !peer_owner_planning(o) || !peer_plan_sample(4)) return false;
    if (peer_rcs.selected)
        return peer_render_inspect(o) && peer_rcs_finish(o,pmm_phys_to_virt(dma),dma,peer_owner_planning,peer_flush_lines) &&
            peer_rcs.display_pages==BDW_PRIVATE_PAGES && peer_owner_planning(o);
    return peer_plan_run(o,o->binding.image,peer_owner_planning);
}

static uint64_t peer_owner_now(void *ctx)
{
    return ctx == &edp_session ? now(NULL) : 0;
}

static bool peer_owner_run(struct edp_adapter *a)
{
    return bdw_frame_takeover(&peer_owner,a,peer_owner_now,peer_owner_sample,
        peer_owner_boundary,peer_owner_draw,peer_owner_plan);
}

static void peer_owner_report(void)
{
    const struct bdw_frame_owner *o = &peer_owner;
    const struct bdw_frame_binding *b = &o->binding;
    if (peer_rcs.selected)
        console_printf("intel-render-ggtt: v=1 pinned=%u passes=%u pairs=%u fault=%u stores=0 authority=none\n",
            (uint64_t)peer_rcs.table_pinned,(uint64_t)peer_rcs.inspections,
            (uint64_t)peer_rcs.pairs,(uint64_t)peer_rcs.fault);
    if (peer_rcs.selected)
        console_printf("intel-private-vm: v=1 state=%u va=%x physical=%x page=%u frame=%u binds=%u returns=%u pte_stores=%u display_pages=%u submitted=0 ggtt_stores=0\n",
            (uint64_t)peer_rcs.vm.state,(uint64_t)BDW_VM_FRAME,peer_rcs.vm.frame,peer_rcs.page_serial,
            peer_rcs.frame_serial,(uint64_t)peer_rcs.vm.binds,(uint64_t)peer_rcs.vm.returns,(uint64_t)peer_rcs.vm.stores,(uint64_t)peer_rcs.display_pages);
    if (peer_rcs.selected)
        console_printf("intel-peer-rcs: v=2 ring=%x serial=%u dma=%x descriptor=%x mapped=0 planned=%u begin=%u end=%u checks=%u drained=%u verified=%u scrubbed=%u submitted=0 l3=0 destination=0 authority=none\n",
            (uint64_t)BDW_RENDER_FIRST*4096,peer_rcs.serial,peer_rcs.config.physical,peer_rcs.descriptor,(uint64_t)peer_rcs.planned,
            peer_rcs.begin,peer_rcs.end,(uint64_t)peer_rcs.checks,(uint64_t)peer_rcs.drained,
            (uint64_t)peer_rcs.verified,(uint64_t)peer_rcs.scrubbed);
    console_printf("intel-peer-owner: v=1 phase=%u failed=%u checks=%u begin=%u planned=%u end=%u limit=%u display=%u guard=%u cpu=%x dma=%x upper=%u lower=%u image=%x peer_end=%u graphics_end=%u hardware=0 authority=none\n",
        (uint64_t)o->phase,(uint64_t)o->failed,(uint64_t)o->checks,o->begin,o->planned,o->end,
        b->deadline,b->display,b->guard,b->cpu_root,b->dma_root,b->upper,b->lower,b->image,b->peer_end,b->graphics_end);
}
