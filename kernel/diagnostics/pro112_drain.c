#include "pro112_drain.h"

enum { STATUS=0x41000000, LIMIT_US=100000, IOTLB=0x108 };
static bool emulated(const struct pro112_drain *d) {
#ifdef PRO112_DRAIN_TEST
    return d->io.q35;
#else
    (void)d;
    return false;
#endif
}

static bool held(struct pro112_drain *d) {
    if (d->self!=d) return false;
    uint64_t now=d->io.guard(d->io.ctx);
    if (!now || now<d->last) return false;
    if (!d->first) d->first=now;
    d->last=now;
    /* The supervised qtest transport crosses process boundaries on every
     * guard and register read. Only its VM profile gets the longer limit. */
    return now-d->first<=(emulated(d)?2000000:LIMIT_US);
}

static bool read32(struct pro112_drain *d,unsigned reg,uint32_t *out) {
    if (!held(d) || !d->io.read(d->io.ctx,reg,out) || *out==UINT32_MAX) return false;
    d->reads++;
    return held(d);
}

static bool check(struct pro112_drain *d,unsigned reg,uint32_t expected) {
    uint32_t v;
    return read32(d,reg,&v) && v==expected;
}

static bool pair(struct pro112_drain *d,unsigned reg,uint64_t *out) {
    uint32_t hi,lo;
    if (!read32(d,reg+4,&hi) || !read32(d,reg,&lo) || !check(d,reg+4,hi)) return false;
    *out=((uint64_t)hi<<32)|lo;
    return true;
}

static bool frame(struct pro112_drain *d,struct pro112_drain_frame *s) {
    uint64_t cap,ecap,q;
    bool vm=emulated(d);
#ifdef PRO112_DRAIN_GUEST
    /* The 48-bit guest created an adjacent pair in its own pinned RAM.
     * Keep the 39-bit qtest and native inventories fixed. */
    uint64_t ir=d->io.predecessor;
    if (!vm || !d->io.replay_commands || !ir || (ir&4095) || ir+8192>=0x20000000) return false;
    uint64_t expected_cap=0x80d2008c222f0606ull,rt=ir+4096;
    ir+=7;
#else
    uint64_t expected_cap=vm?0x80d2008c22260206ull:0x00d2008020660462ull;
    uint64_t rt=vm?0x1800000:0x7af7b000,ir=vm?0x1801007:0x7af7a007;
#endif
    /* Legacy version, DRD/DWD, IRO and both latched pointers must match
     * before reading the command registers. Never follow a table pointer. */
    return check(d,0x1c,STATUS) && check(d,0,0x10) &&
        pair(d,8,&cap) && cap==expected_cap &&
        pair(d,16,&ecap) && ecap==(vm?0xf00f4a:0xf010da) &&
        pair(d,0x20,&s->root) && s->root==rt &&
        pair(d,0xb8,&s->irta) && s->irta==ir &&
        check(d,0x34,0) && pair(d,0x80,&q) && !q && pair(d,0x88,&q) && !q &&
        pair(d,0x90,&q) && !q && (vm || read32(d,0x64,&s->pmen)) &&
        pair(d,0x28,&s->context) && pair(d,vm?0xf8:IOTLB,&s->iotlb) &&
        check(d,0x34,0) && check(d,0x1c,STATUS);
}

static bool same(const struct pro112_drain_frame *a,const struct pro112_drain_frame *b) {
    return a->context==b->context && a->pmen==b->pmen &&
           a->root==b->root && a->irta==b->irta;
}

bool pro112_drain_inventory(struct pro112_drain *d,struct pro112_drain_io io) {
    if (!d || d->self || !io.ctx || !io.guard || !io.read) return false;
    *d=(struct pro112_drain){.self=d,.io=io};
    for (unsigned i=0;i<2;i++) {
        if (!frame(d,&d->view[i])) return false;
        d->samples++;
    }
    const struct pro112_drain_frame *a=d->view,*b=a+1;
    d->observed=same(a,b) && a->iotlb==b->iotlb && held(d) && d->last>d->first;
    return d->observed;
}

#ifdef PRO112_DRAIN_TEST
/* A global IOTLB request with BOTH drains. Register completion covers
 * the participating remapper's untranslated memory traffic only. Even
 * success grants no reuse, peer reset or live device authority. */
bool pro112_drain_exercise(struct pro112_drain *d,struct pro112_drain_io io) {
    if (!io.write || !pro112_drain_inventory(d,io)) return false;
    const struct pro112_drain_frame *a=d->view;
    uint64_t done=0x1203000000000000ull;
    unsigned high=(emulated(d)?0xf8:IOTLB)+4;
    /* Select the initial state independently of what the device returns.
     * The photographed run's saved inventory had a global result with
     * DID 3 and neither drain bit. Neither profile admits an old DR+DW. */
    bool initial=io.replay_commands ?
        a->context==0x2800000000000000ull && a->iotlb==0x1200000300000000ull :
        (!a->context || a->context==0x0800000000000000ull) &&
        (!a->iotlb || a->iotlb==0x0200000000000000ull);
    if (a->pmen || !initial || !check(d,0x1c,STATUS) ||
        !check(d,0x2c,a->context>>32) || !check(d,0x34,0) ||
        !check(d,high,a->iotlb>>32) || !held(d)) return false;
    d->attempts++;
    if (!io.write(io.ctx,high,0x90030000) || !held(d)) return false;
    while (d->polls<256) {
        uint32_t v;
        d->polls++;
        if (!check(d,0x1c,STATUS) || !check(d,0x34,0) ||
            !check(d,0x2c,a->context>>32) || !read32(d,high,&v)) return false;
        if (v & 0x80000000u) {
            if ((v & ~0x06000000u)!=0x90030000u) return false;
            continue;
        }
        if (v!=done>>32) return false;
        for (unsigned i=0;i<2;i++) {
            struct pro112_drain_frame after={0};
            if (!frame(d,&after) || !same(a,&after) || after.iotlb!=done) return false;
        }
        d->complete=held(d);
        return d->complete;
    }
    return false;
}
#endif
