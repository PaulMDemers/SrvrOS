/* Only the separate passive recipe can enter this code. */
#if !defined(SRVROS_PRO121_CACHE_INVENTORY) || defined(SRVROS_PRO121_WAKE) || defined(SRVROS_PRO121_HELD)
#error Incompatible publication recipe
#endif
#include "pro121_publish.h"
static struct {
    struct publish_run runs[12];
    unsigned done,flags_or,flags_and;
    bool ready,complete;
} publication;

#ifdef SRVROS_PRO121_SELECT
static bool publish_live(struct private_trial *,unsigned,const struct scanout_memory_cpu *,unsigned);
#include "pro121_select.inc"
#endif

static bool publish_primary(const struct private_trial *t,unsigned checkpoint,uint64_t base,uint64_t end) {
    const struct pro121_watch *w=&t->watch;
    if(checkpoint>1 || !census[checkpoint].complete || !w->baseline ||
       w->entries!=P121_MAX_TABLE || w->passes!=2*(checkpoint+1) || w->drift || w->hits ||
       !p121_ring_held() || !vmm_diagnostic_sole_kernel_root(census[checkpoint].root) ||
       !publish_supported() || !base || base>=end || end>0xb0000000)return false;
    unsigned all=4095,any=0;
    uint64_t first=w->baseline[0]&~4095ull;
    for(unsigned i=0;i<4000;i++) {
        uint64_t raw=w->baseline[i],pa=raw&~4095ull;
        if(!(raw&1) || pa<base || pa>=end || pa!=first+4096ull*i)return false;
        all&=raw&4095;
        any|=raw&4095;
    }
    if(!checkpoint) {
        if(publication.ready || publication.done)return false;
        publication.flags_or=any;
        publication.flags_and=all;
        publication.ready=true;
    } else {
        if(!publication.ready || publication.done!=12 || publication.complete ||
           publication.flags_or!=any || publication.flags_and!=all ||
           publication.runs[11].end>census[1].begin)return false;
#ifdef SRVROS_PRO121_SELECT
        if(sel.failed || sel.done!=2*SEL_STEPS || sel.step[sel.done-1].end>census[1].begin)return false;
#endif
        publication.complete=true;
    }
    return true;
}

static bool publish_live(struct private_trial *t,unsigned n,const struct scanout_memory_cpu *lease,unsigned verified) {
    struct private_band *b=&t->band[n];
    const struct cache_run *r=&census[0].run[n];
    return publication.ready && !publication.complete && census[0].complete &&
        t->phase==3 && t->verified==verified && t->created==6 && !t->returned && !t->reason &&
        t->scanned==1 && !t->watch.hits && !t->watch.drift && p121_ring_held() &&
        vmm_diagnostic_sole_kernel_root(census[0].root) && b->base==r->base &&
        b->base==t->watch.base[n] && b->base+lease->bytes==t->watch.end[n] &&
        r->epoch==lease->memory.epoch && lease->serial>r->serial &&
        b->memory.cpu_serial==lease->serial && lease->memory.object==&b->memory &&
        b->memory.state==MEM_RAM && !b->memory.dependent && !b->memory.registered &&
        !b->memory.range.object && !b->memory.publication.object && !b->returning &&
        lease->bytes==4096ull*b->pages && lease->physical==b->base &&
        private_validate(b,b->base,b->pages);
}
static bool publish_band(struct private_trial *t,unsigned n,const struct scanout_memory_cpu *lease) {
    if(n>=6 || publication.done!=2*n)return false;
    for(unsigned pass=0;pass<2;pass++) {
        if(!publish_live(t,n,lease,n))return false;
        unsigned j=publication.done;
        struct publish_run *r=&publication.runs[j];
        if(!publish_pattern(r,pmm_phys_to_virt(lease->physical),t->band[n].pages,n,pass) ||
           r->begin<(j?publication.runs[j-1].end:census[0].end) ||
           !publish_live(t,n,lease,n))return false;
        ++publication.done;
    }
    return true;
}

#ifndef PRO121_PRIVATE_TEST
static void publish_report(bool ok) {
    console_printf("pro121-publish: complete=%u runs=%u primary=4000 flags_and=%u flags_or=%u line=64 device_reads=0 grants=0\n",
        (uint64_t)(ok && publication.complete),(uint64_t)publication.done,
        (uint64_t)publication.flags_and,(uint64_t)publication.flags_or);
    for(unsigned i=0;i<publication.done;i++) {
        const struct publish_run *r=&publication.runs[i];
        console_printf("pro121-publish: band=%u pass=%u lines=%u pixels=%u padding=%u begin=%u filled=%u flushed=%u end=%u\n",
            (uint64_t)(i/2),(uint64_t)(i%2),(uint64_t)r->lines,(uint64_t)r->pixels,
            (uint64_t)r->padding,r->begin,r->filled,r->flushed,r->end);
    }
}
#endif
