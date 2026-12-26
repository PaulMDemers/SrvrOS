/* CPU0 broker with the real PCI claim and PMM. Each uncertain requester
 * gets its own domain and stays quarantined for the rest of that process. */
#include "dma_fixture.h"
#include <srvros/device_watch.h>

struct engine {
    struct pci_claim claim;
    struct dma_domain domain;
    struct dma_buffer data;
    struct dma_pool pool;
    struct dma_request last;
    uint64_t pa;
    unsigned published,drains;
    struct device_watch *expire;
    unsigned blocks;
    bool seal_at_guard,seal_inside,fail_publish,return_in_drain,lose_on_publish,guard_lost;
};
static bool guard(void *ctx,uint16_t id) {
    (void)id;
    struct engine *e=ctx;
    assert(!e->blocks); /* No driver probe after revocation. */
    if (e->seal_at_guard) {
        e->seal_at_guard=false;
        assert(dma_domain_seal(&e->domain));
    }
    return !e->guard_lost;
}
static bool map(void *ctx,const struct dma_mapping *m) {
    ((struct engine *)ctx)->pa=m->physical;
    return true;
}
static bool sync_range(void *ctx,const struct dma_mapping *m,bool device) {
    (void)device;
    return map(ctx,m);
}
static bool ready(void *ctx) { return ctx!=NULL; }
static unsigned pending(struct engine *e) {
    unsigned count=UINT32_MAX;
    assert(dma_domain_pending(&e->domain,&count));
    return count;
}
static bool publish(void *ctx,const struct dma_request *r) {
    struct engine *e=ctx;
    assert(dma_domain_state(&e->domain)==DMA_BUSY && r->ticket && pending(e));
    assert(!dma_submit(&e->domain,&e->data,0,1,DMA_TO_DEVICE,publish,e));
    assert(!dma_domain_drain(&e->domain));
    e->last=*r;
    e->published++;
    if (e->lose_on_publish) e->guard_lost=true;
    if (e->seal_inside) assert(dma_domain_seal(&e->domain));
    if (e->expire) assert(device_watch_poll(e->expire,15)==WATCH_BLOCKED);
    return !e->fail_publish;
}
static bool drain(void *ctx) {
    struct engine *e=ctx;
    e->drains++;
    assert(!dma_submit(&e->domain,&e->data,0,1,DMA_TO_DEVICE,publish,e));
    if (e->return_in_drain) {
        assert(pending(e)==1 && dma_complete(&e->domain,e->last.ticket));
        assert(!pending(e));
    }
    return true; /* Deliberately overclaims success if a return went missing. */
}
static void setup_engine(struct engine *e,unsigned i,bool pool) {
    const struct pci_device *d=devices+i;
    const struct dma_provider io={e,guard,guard,map,sync_range,ready,drain,map,ready,map};
    assert(pci_claim_open(&e->claim,&d,1));
    assert(dma_domain_open(&e->domain,&e->claim,&io,32));
    assert(!dma_domain_seal(&e->domain) && !pending(e));
    if (pool) {
        assert(dma_pool_open(&e->domain,&e->pool,0x800000,8192,DMA_BIDIRECTIONAL));
        struct dma_span span;
        assert(dma_pool_take(&e->domain,&e->pool,1,&span));
    } else {
        assert(dma_alloc_buffer(&e->domain,&e->data,0x800000,4096,DMA_TO_DEVICE));
        assert(dma_sync_for_device(&e->domain,&e->data));
    }
    assert(!dma_submit(&e->domain,&e->data,0,64,DMA_TO_DEVICE,publish,e));
}
static void open_engine(struct engine *e,unsigned i,bool pool) {
    setup_engine(e,i,pool);
    assert(dma_domain_start(&e->domain));
}
static bool send(struct engine *e,uint64_t offset) {
    return dma_submit(&e->domain,&e->data,offset,32,DMA_TO_DEVICE,publish,e);
}
static void close_engine(struct engine *e) {
    assert(dma_domain_drain(&e->domain) && e->drains==1 && !pending(e));
    assert(dma_sync_for_cpu(&e->domain,&e->data));
    assert(dma_unmap_buffer(&e->domain,&e->data) && dma_domain_close(&e->domain));
    assert(pci_claim_release(&e->claim));
}
static void ranges(void) {
    struct engine a={0},b={0};
    open_engine(&a,0,false);
    open_engine(&b,1,false);
    struct dma_domain copy=a.domain;
    struct dma_buffer alias=a.data;
    assert(!dma_domain_seal(&copy) && !dma_domain_pending(&copy,&a.drains));
    assert(!dma_submit(&copy,&a.data,0,1,DMA_TO_DEVICE,publish,&a));
    assert(!dma_submit(&a.domain,&alias,0,1,DMA_TO_DEVICE,publish,&a));
    assert(!dma_submit(&a.domain,&b.data,0,1,DMA_TO_DEVICE,publish,&a));
    assert(!dma_submit(&a.domain,&a.data,0,1,DMA_FROM_DEVICE,publish,&a));
    assert(!dma_submit(&a.domain,&a.data,0,0,DMA_TO_DEVICE,publish,&a));
    assert(!dma_submit(&a.domain,&a.data,7,UINT64_MAX,DMA_TO_DEVICE,publish,&a));
    assert(!send(&a,UINT64_MAX) && !send(&a,4065));
    uint64_t ids[DMA_REQUEST_LIMIT];
    for (unsigned i=0;i<DMA_REQUEST_LIMIT;i++) {
        assert(send(&a,32*i));
        ids[i]=a.last.ticket;
        assert(a.last.iova==0x800000+32*i && a.last.bytes==32 && a.last.direction==DMA_TO_DEVICE);
        assert(!send(&a,32*i+1) && !dma_sync_for_cpu(&a.domain,&a.data));
    }
    assert(!send(&a,4064) && a.published==DMA_REQUEST_LIMIT);
    assert(!dma_complete(&copy,ids[0]) && pending(&a)==DMA_REQUEST_LIMIT);
    for (unsigned i=DMA_REQUEST_LIMIT;i;i--) assert(dma_complete(&a.domain,ids[i-1]));
    assert(!pending(&a) && dma_sync_for_cpu(&a.domain,&a.data));
    assert(!send(&a,0) && dma_sync_for_device(&a.domain,&a.data));
    a.seal_inside=true;
    assert(send(&a,0) && a.last.ticket!=ids[0] && dma_domain_state(&a.domain)==DMA_SEALED);
    assert(!send(&a,32) && dma_domain_seal(&a.domain));
    assert(send(&b,0) && b.last.ticket!=a.last.ticket);
    a.return_in_drain=true;
    close_engine(&a);
    assert(pending(&b)==1 && dma_complete(&b.domain,b.last.ticket));
    assert(dma_domain_seal(&b.domain) && dma_sync_for_cpu(&b.domain,&b.data));
    assert(!dma_sync_for_device(&b.domain,&b.data));
    assert(dma_domain_drain(&b.domain) && dma_unmap_buffer(&b.domain,&b.data));
    assert(dma_domain_close(&b.domain) && pci_claim_release(&b.claim));
    assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
}
static void seal_before_publish(void) {
    struct engine e={0};
    open_engine(&e,0,false);
    e.seal_at_guard=true;
    assert(!send(&e,0) && !e.published && !pending(&e));
    assert(dma_domain_state(&e.domain)==DMA_SEALED);
    close_engine(&e);
}
static void pool_bounds(void) {
    struct engine e={0};
    open_engine(&e,0,true);
    struct dma_buffer *b=&e.pool.backing;
    assert(!dma_submit(&e.domain,b,4096,1,DMA_FROM_DEVICE,publish,&e));
    assert(dma_submit(&e.domain,b,4032,64,DMA_FROM_DEVICE,publish,&e));
    assert(!dma_submit(&e.domain,b,4000,33,DMA_TO_DEVICE,publish,&e));
    assert(dma_domain_seal(&e.domain));
    struct dma_span span;
    assert(!dma_pool_take(&e.domain,&e.pool,1,&span));
    assert(!dma_submit(&e.domain,b,0,1,DMA_TO_DEVICE,publish,&e));
    assert(dma_complete(&e.domain,e.last.ticket));
    assert(dma_pool_address(&e.domain,&e.pool,0x800000,4096));
    assert(dma_domain_drain(&e.domain) && dma_pool_close(&e.domain,&e.pool));
    assert(dma_domain_close(&e.domain) && pci_claim_release(&e.claim));
}
static void retained(struct engine *e) {
    assert(dma_domain_state(&e->domain)==DMA_QUARANTINED);
    assert(pci_claim_state(&e->claim)==PCI_QUARANTINED);
    assert(!dma_sync_for_cpu(&e->domain,&e->data) && !dma_unmap_buffer(&e->domain,&e->data));
    assert(!dma_domain_drain(&e->domain) && !dma_domain_close(&e->domain));
    assert(!pci_claim_release(&e->claim) && !send(e,64));
    assert(pmm_frames_have_tag(e->pa,1,PMM_FRAME_DMA_PINNED));
}
static bool block(void *ctx) {
    struct engine *e=ctx;
    assert(!e->blocks++);
    return !e->guard_lost;
}
static void watch_lifecycle(void) {
    struct engine a={0},b={0};
    struct device_watch watch={0};
    setup_engine(&a,0,false);
    setup_engine(&b,1,false);
    assert(!dma_watch_bind(&a.domain,&watch));
    struct device_watch wrong={0},stale={0};
    struct watch_target target={.generation=a.domain.generation,.requester=0x200};
    assert(device_watch_start(&wrong,(struct watch_target){.generation=a.domain.generation,.requester=0xa0},10,5,12,block,&a));
    assert(device_watch_start(&stale,(struct watch_target){.generation=b.domain.generation,.requester=0x200},10,5,12,block,&a));
    assert(!dma_watch_bind(&a.domain,&wrong) && !dma_watch_bind(&a.domain,&stale));
    assert(device_watch_start(&watch,target,10,5,12,block,&a));
    struct device_watch copy=watch;
    assert(!dma_watch_bind(&a.domain,&copy) && !device_watch_progress(&copy));
    assert(dma_watch_bind(&a.domain,&watch) && !dma_watch_bind(&b.domain,&watch));
    assert(!dma_watch_bind(&a.domain,&watch) && !dma_watch_close(&a.domain));
    struct dma_buffer extra={0};
    assert(!dma_alloc_buffer(&a.domain,&extra,0x801000,4096,DMA_TO_DEVICE));
    assert(dma_domain_start(&a.domain) && send(&a,0));
    assert(!dma_watch_close(&a.domain) && dma_complete(&a.domain,a.last.ticket));
    assert(dma_domain_seal(&a.domain) && dma_domain_drain(&a.domain));
    assert(dma_sync_for_cpu(&a.domain,&a.data) && !dma_unmap_buffer(&a.domain,&a.data));
    assert(dma_watch_close(&a.domain) && !dma_watch_close(&a.domain));
    assert(!dma_unmap_buffer(&a.domain,&a.data) && !dma_domain_close(&a.domain));
    assert(device_watch_poll(&watch,12)==WATCH_DONE && !a.blocks);
    assert(dma_unmap_buffer(&a.domain,&a.data) && dma_domain_close(&a.domain));
    assert(pci_claim_release(&a.claim) && !dma_watch_bind(&b.domain,&watch));
    assert(dma_domain_start(&b.domain));
    close_engine(&b);
    assert(!pmm_tagged_frames(PMM_FRAME_DMA_PINNED));
}
static bool refuse_config(void *ctx,uint16_t source) {
    unsigned *attempts=ctx;
    assert(source==0xa0 && !(*attempts)++);
    return false;
}
static void watch_failures(void) {
    struct engine a[4]={0};
    struct device_watch watches[4]={0};
    unsigned attempts=0;
    struct dma_cutoff stop={0};
    struct dma_cutoff_ops io={&attempts,NULL,refuse_config};
    for (unsigned i=0;i<4;i++) {
        setup_engine(a+i,i,false);
        struct watch_target target={.generation=a[i].domain.generation};
        assert(pci_claim_requester(&a[i].claim,&target.requester));
        assert(device_watch_start(watches+i,target,10,5,12,block,a+i));
        assert(!dma_cutoff_arm(&a[i].domain,&stop,devices+i,&io));
        assert(dma_watch_bind(&a[i].domain,watches+i));
        if (i==2) assert(dma_cutoff_arm(&a[i].domain,&stop,devices+i,&io));
        if (i) assert(dma_domain_start(&a[i].domain));
    }
    assert(device_watch_poll(watches,15)==WATCH_BLOCKED && !dma_domain_start(&a->domain));
    a[1].expire=watches+1;
    assert(!send(a+1,0) && a[1].published==1);
    assert(send(a+2,0));
    a[2].guard_lost=true;
    assert(device_watch_poll(watches+2,15)==WATCH_UNCERTAIN);
    assert(!dma_complete(&a[2].domain,a[2].last.ticket));
    assert(!dma_cutoff_trip(&stop) && stop.attempted && !stop.fenced && !stop.blocked);
    assert(!dma_cutoff_trip(&stop) && attempts==1);
    assert(dma_domain_drain(&a[3].domain) && dma_sync_for_cpu(&a[3].domain,&a[3].data));
    assert(dma_watch_close(&a[3].domain) && device_watch_poll(watches+3,15)==WATCH_BLOCKED);
    for (unsigned i=0;i<4;i++) {
        retained(a+i);
        assert(a[i].blocks==1 && !dma_watch_close(&a[i].domain));
    }
    assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==4);
    puts("PASS DMA watch grant, late publication, uncertain IRQ and missed close deadline");
}
int main(int argc,char **argv) {
    memory_setup();
    if (argc==2 && !strcmp(argv[1],"watch")) {
        watch_lifecycle();
        watch_failures();
        return 0;
    }
    assert(argc==1);
    ranges();
    seal_before_publish();
    pool_bounds();
    devices[device_count++]=(struct pci_device){.bus=3,.vendor_id=0x1234};
    devices[device_count++]=(struct pci_device){.bus=3,.device=1,.vendor_id=0x1234};
    struct engine a[6]={0};
    for (unsigned i=0;i<6;i++) open_engine(a+i,i,false);
    a[0].fail_publish=true;
    assert(!send(a,0));
    assert(send(a+1,0) && !dma_domain_drain(&a[1].domain) && a[1].drains==1);
    assert(send(a+2,0) && send(a+3,0));
    uint64_t old=a[2].last.ticket;
    assert(dma_complete(&a[2].domain,old) && send(a+2,0));
    assert(!dma_complete(&a[2].domain,old));
    assert(!dma_complete(&a[3].domain,a[2].last.ticket));
    a[4].lose_on_publish=true;
    assert(!send(a+4,0) && a[4].published==1);
    /* Reuse every handle and IOVA. A late ticket from the old domain
     * must never satisfy the new request at the same address. */
    assert(send(a+5,0));
    old=a[5].last.ticket;
    assert(dma_complete(&a[5].domain,old));
    close_engine(a+5);
    a[5]=(struct engine){0};
    open_engine(a+5,5,false);
    assert(send(a+5,0) && old!=a[5].last.ticket && !dma_complete(&a[5].domain,old));
    for (unsigned i=0;i<6;i++) retained(a+i);
    assert(pmm_tagged_frames(PMM_FRAME_DMA_PINNED)==6);
    puts("PASS DMA cutoff, exact range tickets, IRQ completion during drain and retained failures");
}
