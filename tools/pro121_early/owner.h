/* Serialized, single boot, host-only owner. No kernel or MMIO adapter.
 * External holds are inputs to this experiment, never outputs of PCI,
 * an idle engine sample, or an unchanged table. */
#if !__STDC_HOSTED__ || !defined(SRVROS_DMA_HOST_TEST)
#error host DMA fixture only
#endif
#include <srvros/dma.h>
#include <srvros/scanout_handoff.h>
#include "../../kernel/diagnostics/pro121_pipeline.h"
#include "bridge.h"
#include "post_exit.h"

enum result { IDLE, ACQUIRING, DECLINED, QUARANTINE, RESTORED };
struct evidence {
    struct p121_snapshot snapshot;
    uint64_t epoch, groups[4];
    unsigned grants[2];
    bool sole_cpu, audio_idle, irqs_owned, unchanged_remappers, wifi_fenced;
    bool ssd_reserved, ahci_running, usb_unchanged, psr_unchanged;
};
struct source {
    struct evidence current;
    struct post_provider post;
    struct p121_model_io traffic;
    bool (*prerequisites)(void);
    void (*sample)(struct source *,const struct display_access_token *,const uint64_t *);
    void (*event)(enum boundary,unsigned);
};
static struct {
    enum result state;
    struct source *source;
    struct early_pair pair;
    struct pci_claim claims[4];
    uint64_t groups[4];
    unsigned count, maps;
    struct dma_domain domain;
    struct dma_pool pools[6];
    struct p121_model queue, retirement;
    struct post_state post;
    uint64_t flights[6];
    unsigned presented;
    bool lost, drained;
} boot;
static const unsigned pages[]={1400,1400,1360,1400,1400,1360};
static struct pci_device expected[26]; /* Pinned fixture, in enumeration order. */

static bool inventory_matches(void) {
    if(pci_device_count()!=26)return false;
    for(unsigned i=0;i<26;i++)
        if(memcmp(pci_device_at(i),expected+i,sizeof *expected))return false;
    return true;
}
static bool snapshot_read(void *ctx,struct p121_snapshot *out) {
    if(ctx!=boot.source)return false;
    *out=boot.source->current.snapshot;
    return true;
}
static bool notify_loss(uint64_t epoch) {
    if(!epoch || boot.state!=ACQUIRING || boot.pair.token.epoch!=epoch)return false;
    boot.lost=true;
    return true;
}
static bool groups_held(bool attached) {
    for(unsigned i=0;i<boot.count;i++)
        if(boot.groups[i]!=boot.claims[i].generation ||
           pci_claim_state(boot.claims+i)!=(attached && !i?PCI_ATTACHED:PCI_CLAIMED))
            return false;
    return true;
}
static bool reserved(bool attached) {
    const struct evidence *s=&boot.source->current;
    return boot.state==ACQUIRING && !boot.lost && boot.count==4 &&
        display_access_pinned(&boot.pair.token) && s->epoch==boot.pair.token.epoch &&
        post_live(&boot.post,&boot.source->post) && groups_held(attached) && inventory_matches() &&
        !memcmp(boot.groups,s->groups,sizeof boot.groups) &&
        s->sole_cpu && s->audio_idle && s->irqs_owned && s->unchanged_remappers &&
        s->wifi_fenced && s->ssd_reserved && s->ahci_running && s->usb_unchanged &&
        s->psr_unchanged && s->grants[0]==HANDOFF_ALL && s->grants[1]==(boot.post.single?0:HANDOFF_ALL) &&
        boot.source->prerequisites() &&
        s->snapshot.exclusion.root==0x1000 && model_queue(&boot.queue);
}

/* The brief traffic block must reopen. The independent outer exclusion
 * stays in force through publication, restoration and the final drain. */
static bool trusted(bool attached) {
    const struct p121_model *r=&boot.retirement;
    const struct p121_exclusion *a=&boot.queue.exclusion,*b=&r->exclusion;
    return reserved(attached) && boot.post.completion && r->state==P121_RETURNED && r->epoch==boot.queue.epoch &&
        r->queue==boot.queue.queue && r->serial==boot.queue.serial &&
        a->root==b->root && a->firmware==b->firmware && a->proxy==b->proxy &&
        a->peer==b->peer && a->submission==b->submission &&
        r->progress.generation>r->baseline && r->progress.pipeline==P121_ALL &&
        r->progress.memory==P121_ALL && r->completed==P121_ALL && r->posted;
}

/* Callbacks execute inside the broker. Never recursively enter its domain. */
static bool guard(void *ctx,uint16_t id) {
    return ctx==&boot && id==0x10 && trusted(true);
}
static bool attach(void *ctx,uint16_t id) {
    boot.source->event(ATTACH,0);
    return guard(ctx,id);
}
static uint64_t bus_address(unsigned i) {
    return 0x40000000ull+(i/3)*0x2000000ull+(i%3)*1400*4096ull;
}
static bool record_map(void *ctx,const struct dma_mapping *m) {
    unsigned i=boot.maps;
    if(!guard(ctx,16) || i>=6 || m->iova!=bus_address(i) || m->direction!=DMA_TO_DEVICE ||
       m->bytes!=pages[i]*4096ull || m->physical<1ull<<32 || m->physical%4096 ||
       m->physical>(1ull<<39)-m->bytes)return false;
    if(m->physical<boot.post.held.start[i/3] ||
       m->physical+m->bytes>boot.post.held.end[i/3])return false;
    for(unsigned j=0;j<i;j++) {
        uint64_t first=boot.pair.physical[j/3][j%3];
        if(m->physical<first+boot.pair.bytes[j] && first<m->physical+m->bytes)return false;
    }
    boot.pair.physical[i/3][i%3]=m->physical;
    boot.pair.bytes[i]=m->bytes;
    ++boot.maps;
    boot.source->event(MAP,i);
    return guard(ctx,16);
}
static bool coherent(void *ctx,const struct dma_mapping *m) {
    if(!guard(ctx,16) || !boot.maps)return false;
    unsigned i=boot.maps-1;
    return m->physical==boot.pair.physical[i/3][i%3] && m->bytes==boot.pair.bytes[i] &&
           m->iova==bus_address(i) && m->direction==DMA_TO_DEVICE;
}
static bool begin_dma(void *ctx) {
    boot.source->event(START,0);
    return boot.maps==6 && guard(ctx,16);
}
static bool stop_dma(void *ctx) {
    boot.source->event(DRAIN,0);
    return guard(ctx,16);
}
/* No per-buffer deallocation or bus-master transition in this profile. */
static bool deny_map(void *ctx,const struct dma_mapping *m) {
    (void)ctx;(void)m;return false;
}
static bool deny_sync(void *ctx,const struct dma_mapping *m,bool device) {
    (void)device;return deny_map(ctx,m);
}
static bool deny_detach(void *ctx) { (void)ctx;return false; }

static bool home_held(const struct early_pair *);
static bool home_checkpoint(const struct early_pair *,enum boundary,unsigned);
static bool home_publish(const struct early_pair *,unsigned);
static bool home_retired(const struct early_pair *,unsigned,unsigned);

bool early_held(const struct early_pair *p) {
    if(boot.post.single)return home_held(p);
    return p==&boot.pair && boot.maps==6 && trusted(true) &&
           dma_domain_state(&boot.domain)==(boot.drained?DMA_DRAINED:DMA_RUNNING);
}
bool early_checkpoint(const struct early_pair *p,enum boundary point,unsigned index) {
    if(boot.post.single)return home_checkpoint(p,point,index);
    if(!early_held(p))return false;
    boot.source->event(point,index);
    if(!early_held(p))return false;
    for(unsigned i=0;i<6;i++)
        if(!dma_pool_matches(&boot.domain,boot.pools+i,pci_device_at(1),DMA_TO_DEVICE,DMA_RUNNING) ||
           dma_pool_address(&boot.domain,boot.pools+i,bus_address(i),p->bytes[i])!=p->cpu[i])
            return false;
    return true;
}
/* Reserve the next front before publication. Keep the current front in
 * flight until its successor has demonstrably retired the old reader. */
static bool publish_run(void *ctx,const struct dma_request *request) {
    unsigned i=*(unsigned *)ctx;
    if(!request->ticket || boot.flights[i] || request->iova!=bus_address(i) ||
       request->bytes!=boot.pair.bytes[i] || request->direction!=DMA_TO_DEVICE)return false;
    boot.flights[i]=request->ticket;
    return true;
}
static bool pending(unsigned expected_count) {
    unsigned n;
    return dma_domain_pending(&boot.domain,&n) && n==expected_count;
}
bool early_publish(const struct early_pair *p,unsigned frame) {
    if(boot.post.single)return home_publish(p,frame);
    if(!early_held(p) || frame!=boot.presented || frame>=6 || !pending(frame?3:0))return false;
    unsigned base=3*(frame%2);
    for(unsigned i=base;i<base+3;i++)
        if(!dma_submit(&boot.domain,&boot.pools[i].backing,0,p->bytes[i],
                       DMA_TO_DEVICE,publish_run,&i))return false;
    return pending(frame?6:3) && early_held(p);
}
bool early_retired(const struct early_pair *p,unsigned frame,unsigned retired) {
    if(boot.post.single)return home_retired(p,frame,retired);
    if(!early_held(p) || frame!=boot.presented || frame>6 || retired!=frame+1 ||
       !pending(!frame || frame==6?3:6))return false;
    if(frame) {
        unsigned base=3*((frame-1)%2);
        for(unsigned i=base;i<base+3;i++) {
            if(!boot.flights[i] || !dma_complete(&boot.domain,boot.flights[i]))return false;
            boot.flights[i]=0;
        }
    }
    ++boot.presented;
    return pending(frame==6?0:3) && early_held(p);
}
static bool prepare_pair(void) {
    const struct dma_provider ops={&boot,guard,attach,record_map,deny_sync,begin_dma,
                                   stop_dma,deny_map,deny_detach,coherent};
    if(!dma_domain_open(&boot.domain,boot.claims,&ops,39))return false;
    for(unsigned i=0;i<6;i++) {
        struct dma_span s;
        if(!dma_pool_open(&boot.domain,boot.pools+i,bus_address(i),pages[i]*4096ull,DMA_TO_DEVICE) ||
           !dma_pool_take(&boot.domain,boot.pools+i,pages[i],&s) ||
           !dma_pool_matches(&boot.domain,boot.pools+i,pci_device_at(1),DMA_TO_DEVICE,DMA_SETUP) ||
           s.bytes!=boot.pair.bytes[i] || s.iova!=bus_address(i) || !s.cpu ||
           s.cpu!=pmm_phys_to_virt(boot.pair.physical[i/3][i%3]))return false;
        boot.pair.cpu[i]=s.cpu;
    }
    return dma_domain_start(&boot.domain) && early_checkpoint(&boot.pair,START,1);
}
static enum result retain(void) {
    boot.state=QUARANTINE;
    if(boot.domain.generation)dma_domain_quarantine(&boot.domain);
    for(unsigned i=0;i<boot.count;i++)pci_claim_quarantine(boot.claims+i);
    return QUARANTINE;
}
static bool release_display(void) {
    return display_access_unpin(&boot.pair.token) && display_access_release(&boot.pair.token,true);
}
static enum result decline(void) {
    if(!groups_held(false))return retain();
    while(boot.count) {
        if(!pci_claim_release(boot.claims+boot.count-1))return retain();
        --boot.count;
    }
    if(!release_display())return retain();
    return boot.state=DECLINED;
}
static bool drain_routes(void *ctx,uint64_t ticket) {
    return reserved(false) && boot.source->traffic.peer_complete(ctx,ticket) &&
        post_completion(&boot.post,&boot.source->post,&boot.retirement,ticket,false) &&
        reserved(false);
}
static bool reopen(void *ctx,uint64_t ticket) {
    return reserved(false) &&
        post_completion(&boot.post,&boot.source->post,&boot.retirement,ticket,true) &&
        reserved(false) && boot.source->traffic.release(ctx,ticket);
}
static bool open_groups(struct source *source,bool report) {
    const struct pci_device *list[26];
    for(unsigned i=0;i<26;i++)list[i]=pci_device_at(i);
    list[0]=pci_device_at(1);list[1]=pci_device_at(2);list[2]=pci_device_at(0);
    for(unsigned i=0;i<4;i++) {
        if(!pci_claim_open(boot.claims+i,list+(i?2+8*(i-1):0),i?8:2))return false;
        boot.groups[i]=boot.claims[i].generation;
        ++boot.count;
        if(report)source->event(CLAIM,i);
        if(boot.lost || !source->prerequisites() || !groups_held(false) || !inventory_matches())return false;
    }
    return true;
}
static enum result start_owner(struct kernel_start entry,struct source *source,bool single) {
    if((boot.state!=IDLE && boot.state!=DECLINED) || !source || !source->sample ||
       !source->event || !source->prerequisites || !source->prerequisites() ||
       !inventory_matches())return DECLINED;
    memset(&boot,0,sizeof boot);
    boot.state=ACQUIRING;
    boot.source=source;
    boot.post.single=single;
    memset(&source->current,0,sizeof source->current);
    if(!intel_bdw_bcs_port_seal() || !display_access_acquire(0x121,&boot.pair.token))
        return boot.state=DECLINED;
    if(!display_access_pin(&boot.pair.token))return retain();
    if(!open_groups(source,true))return decline();
    boot.queue.epoch=boot.pair.token.epoch;
    boot.queue.io.ctx=source;
    boot.queue.io.snapshot=snapshot_read;
    source->sample(source,&boot.pair.token,boot.groups);
    struct p121_model_io traffic=source->traffic;
    if(!traffic.peer_complete || !traffic.release ||
       !post_begin(&boot.post,&source->post,&entry,boot.queue.epoch,boot.groups) ||
       !reserved(false))return decline();
    traffic.peer_complete=drain_routes;
    traffic.release=reopen;
    if(!p121_model_run(&boot.retirement,traffic,boot.queue.epoch))
        return boot.retirement.state==P121_REFUSED?decline():retain();
    /* Re-read the traffic provider's ring under the original lease, even
     * after reopen. Continue checking the independent reservation too. */
    if(!model_queue(&boot.retirement) || !trusted(false) ||
       !post_recheck(&boot.post,&source->post) || !trusted(false))return retain();
    return ACQUIRING;
}

static enum result acquire(struct kernel_start entry,struct source *source,enum scenario trial) {
    enum result status=start_owner(entry,source,false);
    if(status!=ACQUIRING)return status;
    /* From the first possible traffic block onward, never unwind individual runs.
     * Even a clean display return leaves the synthetic domain drained. */
    if(!prepare_pair() || !run_desktop(&boot.pair,trial) ||
       !early_checkpoint(&boot.pair,DRAIN,1) || boot.presented!=7 ||
       !dma_domain_seal(&boot.domain) || dma_domain_state(&boot.domain)!=DMA_SEALED ||
       !pending(0) || !trusted(true) || !dma_domain_drain(&boot.domain))return retain();
    boot.drained=true;
    source->event(RELEASE,0);
    if(!trusted(true) || dma_domain_state(&boot.domain)!=DMA_DRAINED ||
       !close_desktop(&boot.pair) || !trusted(true) || !release_display())return retain();
    return boot.state=RESTORED;
}
