/* Dedicated automatic Pro image, after all GT views have been removed.
 * Only the first register page is mapped. Never follow a DMA address. */
#include <srvros/intel_display_hda.h>

struct p121_hdau {
    struct pro121_gt *g;
    const struct pci_device *audio,*host;
    struct intel_hda_result result;
};

static bool p121_hdau_endpoint(void *ctx,struct intel_hda_endpoint *e) {
    struct p121_hdau *h=ctx;
    const struct pci_device *d=h->audio;
    if(!d || !h->host || !p121_irq_off() || !p121_gt_live(h->g) ||
       pci_read_config32(h->host,0)!=0x16048086 || pci_read_config8(h->host,0x54)!=0x31)
        return false;
    struct package_pci_snapshot p;
    package_pci_read(&p,config_read,(void *)d);
    *e=(struct intel_hda_endpoint){
        .id=p.id,.class_rev=pci_read_config32(d,8),.subsystem=pci_read_config32(d,0x2c),
        .command=p.command,.flags=p.flags,.pm=p.pm,.state=p.state,
        .bar=pci_read_config32(d,0x10),.bar_high=pci_read_config32(d,0x14),
        .reserved=backing_range_reserved(INTEL_HDA_PRO121_BASE,0x4000)};
    return intel_hda_pro121_endpoint_valid(e);
}

static bool p121_hdau_live(struct p121_hdau *h) {
    struct intel_hda_endpoint e;
    const struct intel_hda_endpoint *first=&h->result.endpoint;
    if(!p121_hdau_endpoint(h,&e) || e.pm!=first->pm || e.flags!=first->flags)return false;
    struct backing_adapter *a=h->g->a;
    if(!a->mapped)return p121_gt_guard(h->g);
    struct vmm_alias_observation leaf={0};
    return a->physical==INTEL_HDA_PRO121_BASE &&
        vmm_diagnostic_kernel_alias(a->common.cr3,BACKING_VA,INTEL_HDA_PRO121_BASE,1,39,&leaf,NULL) &&
        leaf.pages==1 && leaf.leaf_sizes==1 && leaf.no_execute && !leaf.user &&
        !leaf.writable && leaf.pat_index==2;
}

static bool p121_hdau_guard(void *ctx) {
    struct p121_hdau *h=ctx;
    const struct x86_cache_io io={NULL,read_cpu,read_msr,now};
    struct x86_cache_snapshot fresh;
    unsigned m,p,e;
    return p121_hdau_live(h) && x86_cache_snapshot(&fresh,&io) &&
        x86_cache_equal(&fresh,&h->g->cpu->before) &&
        x86_cache_page(&fresh,INTEL_HDA_PRO121_BASE,2,&m,&p,&e) && !m && !e;
}
static bool p121_hdau_map(void *ctx) {
    struct p121_hdau *h=ctx;
    return !h->g->firmware && !h->g->a->mapped && p121_hdau_live(h) &&
        p121_gt_view(h->g,INTEL_HDA_PRO121_BASE,0);
}
static bool p121_hdau_unmap(void *ctx) {
    struct p121_hdau *h=ctx;
    return h->g->a->physical==INTEL_HDA_PRO121_BASE && backing_unmap(h->g->a);
}
static bool p121_hdau_read(void *ctx,unsigned off,unsigned width,uint32_t *out) {
    struct p121_hdau *h=ctx;
    if(!out || !intel_hda_read_allowed(off,width) || !h->g->a->mapped || !p121_hdau_live(h))return false;
    if(width==1)*out=*(volatile const uint8_t *)(BACKING_VA+off);
    else if(width==2)*out=*(volatile const uint16_t *)(BACKING_VA+off);
    else if(width==4)*out=*(volatile const uint32_t *)(BACKING_VA+off);
    else return false;
    return true;
}
static void p121_hdau_observe(struct p121_hdau *h,const struct p121_wake *w) {
    if(!w->released || w->routes!=3 || w->retired!=P_COUNT || w->maps!=P_COUNT ||
       w->lease.pinned || w->g->uncertain || !p121_gt_guard(w->g))return;
    for(unsigned i=0;i<3;i++) {
        const struct p121_route *s=&w->route[i];
        if(s->cmd!=6 || s->aude!=0x31 || s->bar!=(INTEL_HDA_PRO121_BASE|4) || s->high ||
           s->active || s->swsci!=0x8000)return;
    }
    for(uint64_t i=0;i<pci_device_count();i++) {
        const struct pci_device *d=pci_device_at(i);
        if(!d || d->bus || d->function)continue;
        if(!d->device)h->host=d;
        if(d->device==3)h->audio=d;
    }
    (void)intel_hda_pro121_observe(&h->result,true,(struct intel_hda_io){
        h,p121_hdau_endpoint,p121_hdau_guard,p121_hdau_map,p121_hdau_read,p121_hdau_unmap,now});
    if(h->result.retained)h->g->uncertain=true;
}

static void p121_hdau_report(const struct intel_hda_result *r) {
    console_printf("pro121-hdau: complete=%u reason=%u maps=%u retired=%u samples=%u reads=%u begin=%u end=%u stable=%u run=%u dma=%u writes=0 followed=0 grant=0\n",
        (uint64_t)r->complete,(uint64_t)r->reason,(uint64_t)r->maps,(uint64_t)r->retired,
        (uint64_t)r->samples,(uint64_t)r->reads,r->begin_us,r->end_us,
        (uint64_t)r->stable,(uint64_t)r->run_mask,(uint64_t)r->dma_mask);
    for(unsigned i=0;i<r->samples;i++) {
        const struct intel_hda_sample *s=&r->sample[i];
        const uint32_t *v=s->global;
        console_printf("pro121-hdau: pass=%u gcap=%u gctl=%u intctl=%u corb=%u corbctl=%u rirb=%u rirbctl=%u position=%u\n",
            (uint64_t)i,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],v[3]|((uint64_t)v[4]<<32),
            (uint64_t)v[5],v[6]|((uint64_t)v[7]<<32),(uint64_t)v[8],v[9]|((uint64_t)v[10]<<32));
        for(unsigned j=0;j<s->streams;j++) {
            v=s->stream[j];
            console_printf("pro121-hdau: pass=%u stream=%u ctl=%u cbl=%u lvi=%u bdl=%u\n",
                (uint64_t)i,(uint64_t)j,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],v[3]|((uint64_t)v[4]<<32));
        }
    }
}
