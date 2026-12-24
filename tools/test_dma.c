#include "dma_fixture.h"

enum step { ATTACH=1, MAP, PUBLISH, START, DRAIN, RETURN, UNMAP, DETACH };
struct fixture {
    struct pci_claim claim;
    struct dma_domain domain;
    struct dma_buffer buffer;
    struct dma_mapping mapping;
    struct dma_provider io;
    uint16_t id;
    unsigned failure, calls;
    bool lose, lost, revoke;
};

static bool call(struct fixture *f, enum step op) {
    assert(dma_domain_state(&f->domain)==DMA_BUSY);
    assert(!dma_domain_close(&f->domain) && !dma_domain_start(&f->domain));
    assert(!pci_claim_release(&f->claim));
    ++f->calls;
    if (f->failure!=op) return true;
    if (f->revoke) return dma_domain_quarantine(&f->domain);
    if (f->lose) f->lost=true;
    return f->lose;
}
static bool check(void *ctx,uint16_t id) {
    struct fixture *f=ctx;
    return !f->lost && id==f->id;
}
static bool attach(void *ctx,uint16_t id) { return check(ctx,id) && call(ctx,ATTACH); }
static bool map(void *ctx,const struct dma_mapping *m) {
    struct fixture *f=ctx;
    f->mapping=*m;
    assert(pmm_frames_have_tag(m->physical,m->bytes/4096,PMM_FRAME_DMA_PINNED));
    for (uint64_t i=0;i<m->bytes;++i) assert(!((uint8_t *)pmm_phys_to_virt(m->physical))[i]);
    return call(ctx,MAP);
}
static bool sync_buffer(void *ctx,const struct dma_mapping *m,bool device) {
    assert(m->bytes && m->physical);
    return call(ctx,device ? PUBLISH : RETURN);
}
static bool start(void *ctx) { return call(ctx,START); }
static bool drain(void *ctx) { return call(ctx,DRAIN); }
static bool unmap(void *ctx,const struct dma_mapping *m) {
    assert(pmm_frames_have_tag(m->physical,m->bytes/4096,PMM_FRAME_DMA_PINNED));
    return call(ctx,UNMAP);
}
static bool detach(void *ctx) { return call(ctx,DETACH); }

static void init(struct fixture *f,unsigned index) {
    const struct pci_device *d=devices+index;
    assert(pci_claim_open(&f->claim,&d,1));
    f->id=requester_id(d);
    f->io=(struct dma_provider){f,check,attach,map,sync_buffer,start,drain,unmap,detach};
}
static bool execute(struct fixture *f,unsigned step) {
    switch (step) {
    case ATTACH: return dma_domain_open(&f->domain,&f->claim,&f->io,32);
    case MAP: return dma_alloc_buffer(&f->domain,&f->buffer,0x400000,8192,DMA_FROM_DEVICE);
    case PUBLISH: return dma_sync_for_device(&f->domain,&f->buffer);
    case START: return dma_domain_start(&f->domain);
    case DRAIN: return dma_domain_drain(&f->domain);
    case RETURN: return dma_sync_for_cpu(&f->domain,&f->buffer);
    case UNMAP: return dma_unmap_buffer(&f->domain,&f->buffer);
    case DETACH: return dma_domain_close(&f->domain);
    default: abort();
    }
}

static void peers(void) {
    struct fixture a={0},b={0};
    uint64_t available=pmm_free_frames();
    init(&a,2);
    init(&b,3);
    assert(!dma_domain_open(&a.domain,&a.claim,&a.io,65));
    assert(execute(&a,ATTACH));
    assert(!dma_domain_open(&b.domain,&b.claim,&a.io,32));
    assert(execute(&b,ATTACH));
    assert(!execute(&a,START) && !execute(&a,UNMAP));
    uint64_t invalid[]={0,1,0x1001,0xfedff000,0xfee00000,0xfffff000,UINT64_MAX-4095};
    for (unsigned i=0;i<sizeof invalid/sizeof *invalid;++i)
        assert(!dma_alloc_buffer(&a.domain,&a.buffer,invalid[i],8192,DMA_BIDIRECTIONAL));
    assert(!dma_alloc_buffer(&a.domain,&a.buffer,4096,4097,DMA_FROM_DEVICE));
    assert(!dma_alloc_buffer(&a.domain,&a.buffer,4096,4096,0));
    assert(execute(&a,MAP) && execute(&b,MAP));
    assert(a.mapping.iova==b.mapping.iova && a.mapping.physical!=b.mapping.physical);
    struct dma_domain copied=a.domain;
    struct dma_buffer alias=a.buffer, spare={0};
    assert(!dma_cpu_address(&copied,&a.buffer) && !dma_cpu_address(&a.domain,&alias));
    assert(!dma_cpu_address(&b.domain,&a.buffer));
    assert(!dma_alloc_buffer(&a.domain,&spare,0x401000,4096,DMA_TO_DEVICE));
    assert(!dma_alloc_buffer(&a.domain,&spare,0x3ff000,8192,DMA_TO_DEVICE));
    assert(!execute(&a,START));
    memset(dma_cpu_address(&a.domain,&a.buffer),0x5a,8192);
    assert(execute(&a,PUBLISH) && !dma_cpu_address(&a.domain,&a.buffer));
    assert(execute(&b,PUBLISH) && execute(&a,START) && execute(&b,START));
    assert(!execute(&a,PUBLISH) && !execute(&a,UNMAP) && !execute(&a,DETACH));
    assert(!dma_alloc_buffer(&a.domain,&spare,0x402000,4096,DMA_TO_DEVICE));
    assert(execute(&a,DRAIN) && !execute(&a,UNMAP) && execute(&a,RETURN));
    assert(*(uint8_t *)dma_cpu_address(&a.domain,&a.buffer)==0x5a);
    assert(!execute(&a,DETACH) && !execute(&a,PUBLISH));
    assert(execute(&a,UNMAP) && execute(&a,DETACH) && pci_claim_release(&a.claim));
    assert(dma_domain_state(&b.domain)==DMA_RUNNING && pmm_free_frames()==available-2);
    for (unsigned s=DRAIN;s<=DETACH;++s) assert(execute(&b,s));
    assert(pci_claim_release(&b.claim) && pmm_free_frames()==available);
    assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
    puts("PASS private DMA pages, direction changes, masks, stale handles, peer continuity and retirement");
}

int main(void) {
    memory_setup();
    peers();
    /* Retain every failed domain rather than fabricating a reset between tests. */
    static struct fixture failed[24];
    for (unsigned i=0;i<24;++i) {
        struct fixture *f=&failed[i];
        devices[4+i]=(struct pci_device){.bus=5,.device=i,.vendor_id=0x1234};
        ++device_count;
        init(f,4+i);
        uint64_t available=pmm_free_frames();
        f->failure=i%8+1;
        f->lose=i>=8;
        f->revoke=i>=16;
        for (unsigned s=ATTACH;s<=f->failure;++s)
            assert(execute(f,s)==(s!=f->failure));
        assert(dma_domain_state(&f->domain)==DMA_QUARANTINED);
        assert(pci_claim_state(&f->claim)==PCI_QUARANTINED);
        assert(!pci_claim_release(&f->claim));
        unsigned calls=f->calls;
        for (unsigned s=ATTACH;s<=DETACH;++s) assert(!execute(f,s));
        assert(f->calls==calls);
        unsigned pinned=f->failure>=MAP && f->failure<=UNMAP ? 2 : 0;
        assert(pmm_free_frames()==available-pinned);
        if (pinned) assert(pmm_frames_have_tag(f->mapping.physical,2,PMM_FRAME_DMA_PINNED));
    }
    puts("PASS 24 DMA provider failures, lost guards and reentrant quarantine cases without retry");
}
