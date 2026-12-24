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
    const struct pci_device *device;
    bool omit_disable;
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
static bool start(void *ctx) {
    struct fixture *f=ctx;
    if (!call(ctx,START)) return false;
    if (!f->device) return true;
    assert(!dma_provider_master(&f->domain,f->device,false));
    bool ok=dma_provider_master(&f->domain,f->device,true);
    assert(!dma_provider_master(&f->domain,f->device,true));
    return ok;
}
static bool drain(void *ctx) {
    struct fixture *f=ctx;
    return call(ctx,DRAIN) && (!f->device || f->omit_disable ||
           dma_provider_master(&f->domain,f->device,false));
}
static bool unmap(void *ctx,const struct dma_mapping *m) {
    assert(pmm_frames_have_tag(m->physical,m->bytes/4096,PMM_FRAME_DMA_PINNED));
    return call(ctx,UNMAP);
}
static bool detach(void *ctx) { return call(ctx,DETACH); }

static void init(struct fixture *f,unsigned index) {
    const struct pci_device *d=devices+index;
    assert(pci_claim_open(&f->claim,&d,1));
    f->id=requester_id(d);
    f->io=(struct dma_provider){f,check,attach,map,sync_buffer,start,drain,unmap,detach,0};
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

static void command(void) {
    static struct fixture attempts[6];
    for (unsigned i=0;i<6;i++) {
        struct fixture *f=&attempts[i];
        unsigned n=device_count++;
        struct pci_device *p=devices+n;
        *p=(struct pci_device){.bus=1,.device=i,.vendor_id=0x1234,.device_id=0x11e8};
        volatile uint32_t *cfg=pci_ecam_config32(1,i,0,0);
        cfg[0]=i==2 ? 0x11e91234 : 0x11e81234;
        cfg[1]=i==3 ? 0xbeef0002 : 0xbeef0402;
        uint32_t original=cfg[1];
        init(f,n);
        f->device=i==1 ? devices : p;
        f->omit_disable=i==4;
        for (unsigned s=ATTACH;s<=PUBLISH;s++) {
            assert(execute(f,s));
            assert(!dma_provider_master(&f->domain,p,true));
        }
        bool granted=i==0 || i>=4;
        assert(execute(f,START)==granted);
        assert(cfg[1]==(granted ? 0xbeef0406 : original));
        if (granted) {
            assert(!dma_provider_master(&f->domain,p,false));
            if (i==5) cfg[0]=0xffffffff;
            assert(execute(f,DRAIN)==(i==0));
        }
        if (i) {
            assert(dma_domain_state(&f->domain)==DMA_QUARANTINED);
            assert(cfg[1]==(granted ? 0xbeef0406 : original));
            assert(!dma_domain_drain(&f->domain) && !pci_claim_release(&f->claim));
        } else {
            assert(cfg[1]==0xbeef0402);
            for (unsigned s=RETURN;s<=DETACH;s++) assert(execute(f,s));
            assert(pci_claim_release(&f->claim));
        }
    }
    puts("PASS provider-only Command transition, wrong source, changed identity, lost fence and missing disable");
}

static bool share(void *ctx,const struct dma_mapping *m) {
    struct fixture *f=ctx;
    assert(m->iova==0x400000 && m->bytes==3*4096 && m->direction==DMA_BIDIRECTIONAL);
    return call(f,PUBLISH);
}

static void pools(void) {
    static struct fixture cases[4];
    static struct dma_pool buffers[4];
    for (unsigned i=0;i<4;i++) {
        struct fixture *f=cases+i;
        struct dma_pool *pool=buffers+i;
        uint64_t available=pmm_free_frames();
        init(f,i);
        if (i) f->io.share=share;
        if (i==2) f->failure=PUBLISH;
        if (i==3) f->failure=RETURN;
        assert(execute(f,ATTACH));
        bool ok=dma_pool_open(&f->domain,pool,0x400000,3*4096,DMA_BIDIRECTIONAL);
        assert(ok==(i==1 || i==3));
        if (!i) {
            assert(!pool->backing.generation && pmm_free_frames()==available);
            assert(execute(f,DRAIN) && execute(f,DETACH) && pci_claim_release(&f->claim));
            continue;
        }
        if (ok) {
            struct dma_span a,b;
            struct dma_pool copy=*pool;
            assert(dma_pool_matches(&f->domain,pool,devices+i,DMA_BIDIRECTIONAL,DMA_SETUP));
            assert(!dma_pool_matches(&f->domain,pool,devices,DMA_BIDIRECTIONAL,DMA_SETUP));
            assert(!dma_pool_matches(&f->domain,pool,devices+i,DMA_FROM_DEVICE,DMA_SETUP));
            assert(!dma_pool_matches(&f->domain,&copy,devices+i,DMA_BIDIRECTIONAL,DMA_SETUP));
            assert(!dma_pool_take(&f->domain,&copy,1,&a));
            assert(!dma_pool_take(&f->domain,pool,UINT64_MAX,&a));
            assert(!dma_pool_address(&f->domain,pool,0x400000,1));
            assert(dma_pool_take(&f->domain,pool,1,&a) && a.cpu && a.iova==0x400000 && a.bytes==4096);
            assert(a.cpu==pmm_phys_to_virt(f->mapping.physical) && a.iova!=f->mapping.physical);
            assert(!dma_cpu_address(&f->domain,&pool->backing));
            assert(!dma_sync_for_device(&f->domain,&pool->backing));
            assert(!dma_sync_for_cpu(&f->domain,&pool->backing));
            assert(execute(f,START) && !dma_pool_close(&f->domain,pool));
            assert(!dma_pool_address(&f->domain,pool,0x400fff,2));
            assert(!dma_pool_address(&f->domain,pool,0x3fffff,1));
            assert(dma_pool_take(&f->domain,pool,2,&b) && b.iova==0x401000 && b.bytes==8192);
            assert((uint8_t *)a.cpu+4096==b.cpu);
            memset(b.cpu,0x3c,8192);
            assert(*(uint8_t *)dma_pool_address(&f->domain,pool,0x402fff,1)==0x3c);
            assert(!dma_pool_address(&f->domain,pool,UINT64_MAX,2));
            assert(!dma_pool_address(&f->domain,pool,0x400000,UINT64_MAX));
            assert(!dma_pool_take(&f->domain,pool,1,&b) && !b.cpu && !b.iova && !b.bytes);
            assert(execute(f,DRAIN) && !dma_pool_address(&f->domain,pool,a.iova,1));
            assert(!dma_unmap_buffer(&f->domain,&pool->backing));
            assert(dma_pool_close(&f->domain,pool)==(i==1));
        }
        if (i==1) {
            assert(execute(f,DETACH) && pci_claim_release(&f->claim));
            assert(pmm_free_frames()==available && !pool->backing.generation);
        } else {
            assert(dma_domain_state(&f->domain)==DMA_QUARANTINED);
            assert(pmm_free_frames()==available-3 && !dma_pool_close(&f->domain,pool));
        }
    }
    puts("PASS coherent DMA pools, translated addresses, bounds, no subpage reuse and retained sync failures");
}

int main(void) {
    memory_setup();
    peers();
    pools();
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
    command();
    puts("PASS 24 DMA provider failures, lost guards and reentrant quarantine cases without retry");
}
