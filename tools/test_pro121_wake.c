/* Host-only transaction. No PCI, native callbacks or device mappings. */
#include <assert.h>
#include <stdio.h>
#include <srvros/intel_gt_boot.h>
#include <srvros/intel_engine_census.h>

struct fixture {
    struct intel_gt_access gt;
    struct display_access_token token;
    uint64_t us;
    unsigned groups, stores, interrupt_at;
    uint32_t request, ack, thread;
    bool excluded;
};
static uint64_t tick(void *p) { return ++((struct fixture *)p)->us; }
static void delay(void *p) { (void)tick(p); }
static bool guard(void *p) {
    struct fixture *f=p;
    return f->excluded && display_access_held(&f->token);
}
static bool read_gt(void *p,uint32_t offset,uint32_t *out) {
    struct fixture *f=p;
    assert(guard(p));
    switch(offset) {
    case INTEL_GT_REQUEST: *out=f->request;return true;
    case INTEL_GT_ACK: *out=f->ack;return true;
    case INTEL_GT_THREAD: assert(f->ack==1);*out=f->thread;return true;
    default: assert(0);return false;
    }
}
static enum intel_gt_write store(void *p,uint32_t offset,uint32_t value) {
    static const uint32_t expected[]={0xffff0000,0x10001,0x10000};
    struct fixture *f=p;
    assert(guard(p) && display_access_pinned(&f->token));
    assert(offset==INTEL_GT_REQUEST && f->stores<3 && expected[f->stores]==value);
    f->stores++;
    f->request=(value&0xffff0000)|((f->request&65535)&~(value>>16))|(value&65535);
    f->ack=f->request&1;
    return GT_WRITE_DONE;
}
static bool group(void *p,unsigned e,uint32_t *words) {
    static const uint32_t pages[]={0x2000,0x12000,0x1a000,0x1c000,0x22000};
    static const uint32_t regs[]={0x30,0x34,0x38,0x3c,0x234,0x238};
    struct fixture *f=p;
    if(!intel_gt_access_check(&f->gt))return false;
    assert(f->stores==2 && e==f->groups%5 && intel_engine_pages[e]==pages[e]);
    for(unsigned i=0;i<6;i++) {
        assert(intel_engine_offsets[i]==regs[i]);
        words[i]=0;
    }
    if(e==1)words[3]=1;
    if(e==2 && f->groups>=5)words[4]=4;
    if(e==3)words[0]=8;
    if(++f->groups==f->interrupt_at)f->excluded=false;
    return intel_gt_access_check(&f->gt);
}
static bool start(struct fixture *f,unsigned grants) {
    assert(display_access_acquire(0x1214754,&f->token));
    return intel_gt_access_open(&f->gt,&f->token,grants,
        (struct intel_gt_io){f,guard,read_gt,store,tick,delay,NULL});
}
int main(void) {
    struct intel_engine_census c;
    struct fixture f={.request=0x10000};
    /* Even granting a hypothetical dedicated image and quiet samples,
     * the Pro observer cannot supply firmware exclusion. */
    struct intel_gt_boot_facts facts={true,true,true,true,true,true,false,true,true,true};
    assert(!intel_gt_boot_grants(&facts));
    assert(!start(&f,intel_gt_boot_grants(&facts)));
    assert(!intel_engine_observe(&c,&f.gt,(struct intel_engine_io){&f,guard,group,tick}));
    assert(!f.groups && !f.stores && display_access_release(&f.token,true));
    facts.excluded=true;
    unsigned grants=intel_gt_boot_grants(&facts);
    assert(grants==GT_ACCESS_REQUIRED);
    f=(struct fixture){.excluded=true,.request=0x10002};
    assert(!start(&f,grants) && !f.stores && display_access_release(&f.token,true));
    f=(struct fixture){.excluded=true,.request=0x10000};
    assert(start(&f,grants));
    assert(intel_engine_observe(&c,&f.gt,(struct intel_engine_io){&f,guard,group,tick}));
    assert(c.complete && !c.stable && c.enabled==2 && c.pending==12 && c.reads==60);
    assert(intel_gt_access_close(&f.gt) && f.stores==3 && f.request==0x10000 && !f.ack);
    assert(display_access_release(&f.token,true));
    /* Last case is terminal. No speculative release after losing the guard. */
    f=(struct fixture){.excluded=true,.request=0x10000,.interrupt_at=6};
    assert(start(&f,grants));
    assert(!intel_engine_observe(&c,&f.gt,(struct intel_engine_io){&f,guard,group,tick}));
    assert(!c.complete && f.groups==6 && !intel_gt_access_close(&f.gt));
    assert(f.stores==2 && f.gt.pinned && !display_access_release(&f.token,true));
    puts("Pro121 simulated wake and five-engine census passed, native grant absent");
}
