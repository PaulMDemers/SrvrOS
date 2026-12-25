#include <srvros/vtd_legacy.h>
#include "dma_fixture.h"

enum { PAGES=14, ROOT=0x1000000, PAGE=4096 };
static _Alignas(PAGE) uint64_t tables[PAGES*512], shadow[PAGES*512];
static struct vtd_requester requesters[]={{0x200,1,97,0},{0xe0,2,113,1}};
static struct vtd_range ranges[4];
static struct vtd_layout layout={tables,ROOT,PAGES,39,requesters,2,ranges,4};
static struct vtd_batch batches[2];

static void invalid_inputs(void) {
    struct vtd_layout l=layout;
    assert(vtd_legacy_build(&l)==PAGES);
    l.pages--;
    assert(!vtd_legacy_build(&l));
    for (size_t i=0;i<l.pages*512;++i) assert(!tables[i]);
    l=layout;
    l.physical_bits=31;
    assert(!vtd_legacy_build(&l));
    l=layout;
    l.devices=(void *)tables;
    assert(!vtd_legacy_build(&l));
    l=layout;
    l.ranges=(void *)tables;
    assert(!vtd_legacy_build(&l));
    struct vtd_requester saved=requesters[1];
    for (unsigned i=0;i<5;++i) {
        switch (i) {
        case 0: requesters[1].domain=1; break;
        case 1: requesters[1].source=0x200; break;
        case 2: requesters[1].interrupt_index=0; break;
        case 3: requesters[1].vector=97; break;
        case 4: requesters[1].vector=31; break;
        }
        assert(!vtd_legacy_build(&layout));
        requesters[1]=saved;
    }
    struct vtd_range old=ranges[1];
    uint64_t bad[]={0,1,ROOT,ROOT+(PAGES-1)*PAGE,0xfee00000,1ull<<39,UINT64_MAX-4095,
                    ranges[0].mapping.physical,ranges[2].mapping.physical};
    for (unsigned i=0;i<sizeof bad/sizeof *bad;++i) {
        ranges[1].mapping.physical=bad[i];
        assert(!vtd_legacy_build(&layout));
    }
    ranges[1]=old;
    ranges[1].mapping.iova=ranges[0].mapping.iova;
    assert(!vtd_legacy_build(&layout));
    ranges[1].mapping.iova=1ull<<48;
    assert(!vtd_legacy_build(&layout));
    ranges[1]=old;
    ranges[1].source=0xff;
    assert(!vtd_legacy_build(&layout));
    ranges[1]=old;
    assert(!vtd_legacy_revoked(&layout,0xffff));
    assert(!vtd_legacy_batch(batches,0,ROOT+1,1));
    assert(!vtd_legacy_batch(batches,0,ROOT,0));
    assert(vtd_legacy_batch(batches,requesters+1,ROOT,1));
    assert(batches[0].words[4]==0x100000014ull);
    /* Two sources sharing a bus and a 2 MiB boundary crossing. */
    requesters[1].source=ranges[2].source=ranges[3].source=0x201;
    ranges[3].mapping.iova=0x600000;
    assert(vtd_legacy_build(&layout)==PAGES);
    l=layout;
    l.arena=shadow;
    assert(vtd_legacy_revoked(&l,0x200)==PAGES);
    assert(!shadow[4*512] && shadow[4*512+2]==tables[4*512+2] && shadow[4*512+2]);
    assert(!memcmp(tables+9*512,shadow+9*512,5*PAGE));
    requesters[1]=saved;
    ranges[2].source=ranges[3].source=saved.source;
    ranges[3].mapping.iova=0x401000;
}

struct peer {
    struct pci_claim claim;
    struct dma_domain domain;
    struct dma_buffer buffers[2];
    unsigned index, count;
    bool retired;
};
static struct peer peers[2];
static bool live, low;
static bool event(const char *name,unsigned index) {
    if (!live) return true;
    printf("%s %u\n",name,index);
    fflush(stdout);
    int value;
    return scanf("%d",&value)==1 && value==1;
}
static bool check(void *ctx,uint16_t id) {
    struct peer *p=ctx;
    return id==requesters[p->index].source;
}
static bool map(void *ctx,const struct dma_mapping *m) {
    struct peer *p=ctx;
    assert(p->count<2);
    ranges[p->index*2+p->count++]=(struct vtd_range){requesters[p->index].source,*m};
    return true;
}
static bool sync_dma(void *ctx,const struct dma_mapping *m,bool device) {
    struct peer *p=ctx;
    return m->bytes==PAGE && (device || (p->count==2 && !p->index));
}
static bool start(void *ctx) { return event("start",((struct peer *)ctx)->index); }
static bool drain(void *ctx) { return event("stop",((struct peer *)ctx)->index); }
#include "vtd_guest_queue.h"
static bool unmap(void *ctx,const struct dma_mapping *m) {
    struct peer *p=ctx;
    assert(!p->index && m->bytes==PAGE);
    if (!p->retired) p->retired=invalidate();
    return p->retired;
}
static bool detach(void *ctx) { return ((struct peer *)ctx)->retired; }

static void prepare(unsigned n) {
    struct peer *p=peers+n;
    p->index=n;
    const struct pci_device *d=&devices[n];
    assert(pci_claim_open(&p->claim,&d,1));
    struct dma_provider io={p,check,check,map,sync_dma,start,drain,unmap,detach,0};
    assert(dma_domain_open(&p->domain,&p->claim,&io,n ? 32 : 48));
    for (unsigned i=0;i<2;++i) {
        uint64_t iova=(n || low ? 0 : 1ull<<39)+0x400000+i*PAGE;
        assert(dma_alloc_buffer(&p->domain,&p->buffers[i],iova,PAGE,i ? DMA_FROM_DEVICE : DMA_TO_DEVICE));
        assert(dma_sync_for_device(&p->domain,&p->buffers[i]));
    }
}

static void images(void) {
    struct vtd_layout l=layout;
    l.arena=shadow;
    assert(vtd_legacy_build(&layout)==PAGES && vtd_legacy_revoked(&l,0x200)==PAGES);
    assert(vtd_legacy_batch(batches,0,ROOT+3*PAGE,0x5149444e));
    assert(vtd_legacy_batch(batches+1,requesters,ROOT+3*PAGE+64,0x51494452));
    memcpy(tables+1024,batches,sizeof batches);
    memcpy(shadow+1024,batches,sizeof batches);
    unsigned clears=0;
    for (unsigned i=0;i<PAGES*512;++i) {
        if (tables[i]!=shadow[i]) {
            assert(tables[i] && !shadow[i]);
            clears++;
        }
        if (live && tables[i]) printf("entry %u %llx %llx\n",8*i,
            (unsigned long long)tables[i],(unsigned long long)shadow[i]);
    }
    assert(clears==9);
}

int main(int argc,char **argv) {
    live=argc==2 && !strcmp(argv[1],"--q35");
    if (live) {
        unsigned mode;
        assert(scanf("%u",&mode)==1 && mode<=1);
        low=mode;
    }
    memory_setup();
    devices[0].vendor_id=devices[1].vendor_id=0x1234;
    devices[0].device_id=devices[1].device_id=0x11e8;
    devices[1].function=0;
    prepare(0);
    prepare(1);
    if (!live) invalid_inputs();
    images();
    assert(dma_domain_start(&peers[0].domain) && dma_domain_start(&peers[1].domain));
    struct peer *p=peers;
    assert(dma_domain_drain(&p->domain));
    assert(dma_sync_for_cpu(&p->domain,p->buffers) && dma_sync_for_cpu(&p->domain,p->buffers+1));
    if (!dma_unmap_buffer(&p->domain,p->buffers)) {
        assert(live && dma_domain_state(&p->domain)==DMA_QUARANTINED);
        assert(!dma_unmap_buffer(&p->domain,p->buffers+1) && !dma_domain_close(&p->domain));
        assert(!pci_claim_release(&p->claim) && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==4);
    } else {
        assert(dma_unmap_buffer(&p->domain,p->buffers+1) && dma_domain_close(&p->domain));
        assert(pci_claim_release(&p->claim) && pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==2);
    }
    assert(dma_domain_state(&peers[1].domain)==DMA_RUNNING);
    if (live) printf("pinned %llu\n",(unsigned long long)pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
    else puts("PASS four-level VT-d image, private domains, shared contexts, retirement and bounds");
}
