#ifndef SRVROS_INTEL_BDW_RENDER_DRAIN_H
#define SRVROS_INTEL_BDW_RENDER_DRAIN_H
#include <srvros/intel_vtd_drain.h>

/* A distinct, single-use graphics request after the peer DR/DW. Keep the
 * original MMIO provider, lifetime and clock origins. Never reset or reuse
 * the first result. This covers system RAM only. */
struct bdw_render_drain {
    const struct bdw_render_drain *self;
    const struct intel_vtd_drain *first;
    struct intel_vtd_drain_source source;
    struct intel_vtd_drain result;
    uint64_t peer_end, deadline;
    void *owner;
    bool (*held)(void *);
    bool complete;
};

static inline bool bdw_render_drain_live(struct bdw_render_drain *r)
{
    const struct intel_vtd_drain *g=r->first;
    const struct intel_vtd_drain_binding *b=&r->source.binding;
    return r->self==r && !r->complete && g && g->object==g && g->complete &&
        g->source && g->source->object==g->source && g->source->consumer==g &&
        !g->busy && !g->retained && !g->reason && g->p.state==VTD_DRAIN_COMPLETE &&
        g->p.writes==1 && !g->p.uncertain && g->p.final==0x1203000000000000ull &&
        g->end && g->end==g->p.last && g->end<=r->peer_end && r->peer_end<r->deadline &&
        g->binding.sequence==1 && b->sequence==2 && b->provider==r &&
        b->owner==g->binding.owner && b->lifetime==g->binding.lifetime &&
        b->root==g->binding.root && b->epoch==g->binding.epoch &&
        b->prepare_begin==g->binding.prepare_begin && b->gt_begin==g->binding.gt_begin &&
        b->hda_begin==g->binding.hda_begin && b->outer_begin==g->binding.outer_begin &&
        g->io.ctx==g->binding.provider && g->io.ctx==g->original_io.ctx &&
        g->io.guard==g->original_io.guard && g->io.read==g->original_io.read &&
        g->io.write==g->original_io.write && g->io.now==g->original_io.now &&
        g->io.pause==g->original_io.pause && g->io.guard(g->io.ctx,g->source) &&
        r->held(r->owner);
}

static inline uint64_t bdw_render_clock(void *ctx)
{
    struct bdw_render_drain *r=ctx;
    const struct intel_vtd_drain_io *io=&r->first->original_io;
    uint64_t at=io->now(io->ctx);
    return at>=r->peer_end && at>=r->result.p.last && at<r->deadline ? at : 0;
}

static inline bool bdw_render_guard(void *ctx,const struct intel_vtd_drain_source *s)
{
    struct bdw_render_drain *r=ctx;
    return s==&r->source && s->consumer==&r->result && bdw_render_drain_live(r);
}

static inline bool bdw_render_read(void *ctx,uint32_t off,uint32_t *out)
{
    struct bdw_render_drain *r=ctx;
    const struct intel_vtd_drain_io *io=&r->first->original_io;
    if (!io->read(io->ctx,off,out)) return false;
    /* Before issuing, the previous completion must still be visible. */
    return off!=0x50c || r->result.p.writes || *out==0x12030000;
}

static inline enum intel_gt_write bdw_render_write(void *ctx,uint32_t off,uint32_t value)
{
    struct bdw_render_drain *r=ctx;
    const struct intel_vtd_drain_io *io=&r->first->original_io;
    if (off!=0x50c || value!=INTEL_VTD_DRAIN_REQUEST ||
        r->result.p.state!=VTD_DRAIN_REQUESTING || r->result.p.attempts!=1 ||
        r->result.p.writes || !bdw_render_drain_live(r) || !bdw_render_clock(r))
        return GT_WRITE_NONE;
    return io->write(io->ctx,off,value);
}

static inline void bdw_render_pause(void *ctx)
{
    const struct bdw_render_drain *r=ctx;
    r->first->original_io.pause(r->first->original_io.ctx);
}

static inline bool bdw_render_drain_run(struct bdw_render_drain *r,
        const struct intel_vtd_drain *first,uint64_t peer_end,uint64_t deadline,
        void *owner,bool (*held)(void *))
{
    if (!r || r->self || !first || !owner || !held || !first->io.guard || !first->io.now ||
        !first->io.read || !first->io.write || !first->io.pause) return false;
    r->self=r;
    r->first=first;
    r->owner=owner;
    r->held=held;
    r->peer_end=peer_end;
    r->deadline=deadline;
    r->source.object=&r->source;
    r->source.binding=first->binding;
    r->source.binding.provider=r;
    r->source.binding.sequence=2;
    const struct intel_vtd_drain_io io={r,bdw_render_guard,bdw_render_read,bdw_render_write,
        bdw_render_clock,bdw_render_pause};
    if (!bdw_render_drain_live(r) || !intel_vtd_drain_run(&r->result,&r->source,io) ||
        !bdw_render_drain_live(r) || !bdw_render_clock(r)) return false;
    r->complete=true;
    return true;
}
#endif
