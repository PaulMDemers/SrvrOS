#include <srvros/intel_bdw_boot_window.h>
#include <srvros/intel_bdw_edp_baseline.h>

enum { SLOT = 16385, OFFSET = 0x820008 };
static const struct scanout_space_range target = {SLOT,1};

bool intel_bdw_boot_window_held(const struct bdw_boot_window *w)
{
    if (!w || w->self!=w || w->closed || !w->bind || !w->guard || !w->range ||
        !w->guard_epoch || w->guard->epoch!=w->guard_epoch || w->guard->object!=w->guard ||
        !w->epoch || !w->serial || w->range->serial!=w->serial ||
        !w->driver || w->range->driver!=w->driver || w->range->lender ||
        w->range->sealed || w->range->firmware) return false;
    return scanout_interval_held(w->range,0xc0000000,0xb0000000,0x10000000,0x2200000,target) &&
        vmm_reserved_guard_readonly_alias_held(w->guard,w->root,0xb4001000,w->view) &&
        vmm_reserved_guard_writer_held(w->guard,w->root,0xc0820000,w->table,&w->bind->page) &&
        vmm_reserved_guard_writer_held(w->guard,w->root,0xc0101000,w->invalidate,&w->bind->page);
}

bool intel_bdw_boot_window_open(struct bdw_boot_window *w, struct bdw_boot_bind *bind,
    struct scanout_interval *range, const struct vmm_reserved_guard *g, uint64_t root,
    uint64_t epoch, uint64_t view, uint64_t table, uint64_t invalidate, const uint64_t baseline[2])
{
    if (!w || w->self || !bind || bind->hold.object || bind->page.object || bind->seed.object ||
        !range || !g || !root || !view || !table || !invalidate || !baseline ||
        ((root|view|table|invalidate)&4095) || view==table || view==invalidate || table==invalidate ||
        (baseline[0]==UINT64_MAX && baseline[1]==UINT64_MAX)) return false;
    *w=(struct bdw_boot_window){.self=w,.bind=bind,.range=range,.guard=g,.root=root,
        .epoch=epoch,.guard_epoch=g->epoch,.serial=range->serial,.driver=range->driver,
        .view=view,.table=table,.invalidate=invalidate,.baseline={baseline[0],baseline[1]}};
    if (!intel_bdw_boot_window_held(w)) {
        w->closed=true;
        return false;
    }
    return true;
}

bool intel_bdw_boot_window_close(struct bdw_boot_window *w)
{
    if (!intel_bdw_boot_window_held(w)) return false;
    const struct bdw_boot_bind *t=w->bind;
    if (w->attempted) {
        if (t->hold.state==BDW_DRAIN_RETURNED) {
            if (t->page.state!=BDW_PAGE_RETURNED || t->page.stores!=2 ||
                t->page.invalidations!=2 || t->page.apertures!=3 ||
                !w->bars.loan || !t->hold.peer_completion_seen || !t->hold.l3_ack) return false;
        } else if (t->hold.state!=BDW_DRAIN_REFUSED || t->page.object) return false;
    } else if (t->hold.object || t->page.object) return false;
    w->closed=true;
    return true;
}

static bool proof(void *ctx,const struct bdw_boot_page_source *s,struct bdw_boot_page_proof *out)
{
    struct bdw_boot_window *w=ctx;
    return intel_bdw_boot_window_held(w) && s==&w->bind->private_source &&
        w->proofs.prove(w->proofs.ctx,s,out) && intel_bdw_boot_window_held(w);
}

static bool peers(void *ctx,const struct bdw_boot_page_source *s,const struct scanout_interval *loan)
{
    struct bdw_boot_window *w=ctx;
    return intel_bdw_boot_window_held(w) && s==&w->bind->private_source &&
        loan==&w->bind->hold.interval && loan->lender==w->range &&
        w->proofs.peer_writes_retired(w->proofs.ctx,s,loan) && intel_bdw_boot_window_held(w);
}

static bool read_entry(void *ctx,uint32_t off,uint64_t *word)
{
    struct bdw_boot_window *w=ctx;
    if (!word || off!=OFFSET || !intel_bdw_boot_window_held(w)) return false;
    *word=*(volatile const uint64_t *)(w->table+8);
    return intel_bdw_boot_window_held(w);
}

static enum intel_gt_write exchange(void *ctx,uint32_t off,uint64_t old,uint64_t replacement)
{
    struct bdw_boot_window *w=ctx;
    if (off!=OFFSET || !intel_bdw_boot_window_held(w)) return GT_WRITE_NONE;
    return intel_bdw_boot_page_store(&w->bind->page,w->guard,w->table,off,old,replacement);
}

static enum intel_gt_write issue(void *ctx)
{
    struct bdw_boot_window *w=ctx;
    if (!intel_bdw_boot_window_held(w)) return GT_WRITE_NONE;
    return intel_bdw_boot_page_invalidate(&w->bind->page,w->guard,w->table,w->invalidate);
}

static bool post(void *ctx)
{
    struct bdw_boot_window *w=ctx;
    return intel_bdw_boot_window_held(w) &&
        intel_bdw_boot_page_post_invalidate(&w->bind->page,w->guard,w->table,w->invalidate);
}

static bool witness(void *ctx,uint64_t physical,uint64_t words[2])
{
    struct bdw_boot_window *w=ctx;
    if (!intel_bdw_boot_window_held(w) ||
        !intel_bdw_boot_page_read_aperture(&w->bind->page,w->guard,w->view,physical,words) ||
        !intel_bdw_boot_window_held(w)) return false;
    return w->bind->page.stores==1 || (words[0]==w->baseline[0] && words[1]==w->baseline[1]);
}

static bool destinations(void *ctx,const struct bdw_boot_drain *d)
{
    struct bdw_boot_window *w=ctx;
    /* Host bridge and GPU are indices 0 and 1. Include bridges, LPC,
     * integrated functions and all downstream requesters in the proof. */
    const uint32_t all_peers=0x03fffffcu;
    if (!intel_bdw_boot_window_held(w) || d!=&w->bind->hold || d->state!=BDW_DRAIN_WAITING ||
        d->interval.lender!=w->range || !d->ticket || d->engine_acks!=31 || d->l3_ack ||
        w->bars.loan || !w->observe) return false;
    struct bdw_bar_completion bars={0};
    uint64_t begin=d->last;
    if (!w->observe(d->io.ctx,d,&bars) || !intel_bdw_boot_window_held(w) ||
        bars.loan!=&d->interval || bars.serial!=d->loan_serial || bars.ticket!=d->ticket ||
        bars.epoch!=w->epoch || bars.root!=w->root || bars.peer_generation!=d->peer_generation ||
        bars.gttmmadr!=all_peers || bars.gmadr!=all_peers ||
        bars.observed_at<begin || bars.observed_at>d->io.now(d->io.ctx)) return false;
    w->bars=bars;
    return true;
}

bool intel_bdw_boot_window_bind(struct bdw_boot_window *w,const struct bdw_boot_page_binding *b,
    const struct bdw_boot_drain_io *drain,const struct bdw_boot_page_io *provider,bdw_bar_observer observe)
{
    if (!intel_bdw_boot_window_held(w) || w->attempted || !b || !drain || !provider ||
        !observe || !provider->ctx || !provider->prove || !provider->peer_writes_retired ||
        b->index!=SLOT || b->mmio!=0xc0000000 || b->aperture!=0xb0000000 ||
        b->aperture_bytes!=0x10000000 || b->fence_end!=0x2200000 || b->surface ||
        b->original!=0x8c001001 || b->driver!=w->driver || b->root!=w->root ||
        b->epoch!=w->epoch || !display_access_pinned(&b->display) ||
        b->marker[0]==w->baseline[0] || b->marker[1]==w->baseline[1]) return false;
    w->attempted=true;
    w->observe=observe;
    w->bind->confirm_destinations=destinations;
    w->proofs=*provider;
    const struct bdw_boot_page_io io={.ctx=w,.prove=proof,.read_pte=read_entry,
        .exchange=exchange,.invalidate=issue,.post_invalidate=post,.read_aperture=witness,
        .peer_writes_retired=peers};
    return intel_bdw_boot_bind_inherited(w->bind,b,w->range,0x8c001000,
        BDW_EDP_BACKING_PAGES*4096ull,drain,&io) && intel_bdw_boot_window_held(w);
}
