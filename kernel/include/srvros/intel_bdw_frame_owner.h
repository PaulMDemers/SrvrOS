#ifndef SRVROS_INTEL_BDW_FRAME_OWNER_H
#define SRVROS_INTEL_BDW_FRAME_OWNER_H
#include <stdbool.h>
#include <stdint.h>

/* Single-use, CPU0-only owner for private RAM and a simulated bind. No GPU
 * publication capability. The parent keeps the display, DMA and PCI holds
 * until this call returns, including on a child failure. */
struct bdw_frame_binding {
    uint64_t display, guard, cpu_root, dma_root, upper, lower, image;
    uint64_t pci_begin, peer_end, graphics_end, deadline;
};
enum bdw_frame_phase {
    BDW_FRAME_EMPTY, BDW_FRAME_ADMIT, BDW_FRAME_DRAW, BDW_FRAME_PLAN,
    BDW_FRAME_CLOSE, BDW_FRAME_RETURNED, BDW_FRAME_REFUSED
};
struct bdw_frame_owner {
    const struct bdw_frame_owner *self;
    struct bdw_frame_binding binding;
    void *parent;
    uint64_t (*now)(void *);
    bool (*sample)(void *, struct bdw_frame_binding *);
    uint64_t begin, last, planned, end;
    unsigned phase, failed, checks;
    bool checking;
};

static inline bool bdw_frame_same(const struct bdw_frame_binding *a, const struct bdw_frame_binding *b)
{
    return a->display == b->display && a->guard == b->guard &&
        a->cpu_root == b->cpu_root && a->dma_root == b->dma_root &&
        a->upper == b->upper && a->lower == b->lower && a->image == b->image &&
        a->pci_begin == b->pci_begin && a->peer_end == b->peer_end &&
        a->graphics_end == b->graphics_end && a->deadline == b->deadline;
}

static inline bool bdw_frame_tick(struct bdw_frame_owner *o)
{
    uint64_t at = o->now(o->parent);
    if (at < o->last || at >= o->binding.deadline) return false;
    o->last = at;
    return true;
}

static inline bool bdw_frame_held(struct bdw_frame_owner *o, unsigned phase)
{
    if (!o || o->self != o || phase < BDW_FRAME_ADMIT || phase > BDW_FRAME_CLOSE ||
        o->phase != phase || o->failed) return false;
    if (o->checking) { o->failed = phase; return false; }
    struct bdw_frame_binding live = {0};
    o->checking = true;
    bool valid = bdw_frame_tick(o) && o->sample(o->parent, &live) &&
        bdw_frame_same(&live, &o->binding) && bdw_frame_tick(o) &&
        o->phase == phase && !o->failed;
    o->checking = false;
    if (valid) ++o->checks;
    else o->failed = phase;
    return valid;
}

typedef bool (*bdw_frame_work)(struct bdw_frame_owner *);

static inline bool bdw_frame_takeover(struct bdw_frame_owner *o, void *parent,
    uint64_t (*clock)(void *), bool (*sample)(void *, struct bdw_frame_binding *),
    bdw_frame_work boundary, bdw_frame_work draw, bdw_frame_work plan)
{
    if (!o || o->self || o->phase || !parent || !clock || !sample || !boundary || !draw || !plan)
        return false;
    *o = (struct bdw_frame_owner){.self=o, .parent=parent, .now=clock, .sample=sample,
        .phase=BDW_FRAME_ADMIT};
    struct bdw_frame_binding *b = &o->binding;
    o->begin = o->last = clock(parent);
    o->checking = true;
    bool sampled = sample(parent,b);
    o->checking = false;
    if (!sampled || o->failed || !b->display || !b->guard || !b->cpu_root || !b->dma_root ||
        !b->upper || !b->lower || b->upper == b->lower || !b->image ||
        ((b->cpu_root | b->dma_root | b->image) & 4095) || !b->pci_begin ||
        b->peer_end <= b->pci_begin || b->graphics_end <= b->peer_end ||
        o->begin < b->graphics_end || b->deadline <= o->begin ||
        !bdw_frame_held(o,BDW_FRAME_ADMIT) || !boundary(o) ||
        !bdw_frame_held(o,BDW_FRAME_ADMIT)) goto refuse;
    o->phase = BDW_FRAME_DRAW;
    if (!bdw_frame_held(o,BDW_FRAME_DRAW) || !draw(o) ||
        !bdw_frame_held(o,BDW_FRAME_DRAW)) goto refuse;
    o->phase = BDW_FRAME_PLAN;
    if (!bdw_frame_held(o,BDW_FRAME_PLAN) || !plan(o) ||
        !bdw_frame_held(o,BDW_FRAME_PLAN)) goto refuse;
    o->planned = o->last;
    o->phase = BDW_FRAME_CLOSE;
    if (!bdw_frame_held(o,BDW_FRAME_CLOSE) || !boundary(o) ||
        !bdw_frame_held(o,BDW_FRAME_CLOSE) || o->last <= o->begin) goto refuse;
    o->end = o->last;
    o->phase = BDW_FRAME_RETURNED;
    return true;
refuse:
    if (!o->failed) o->failed = o->phase;
    o->phase = BDW_FRAME_REFUSED;
    return false;
}
#endif
