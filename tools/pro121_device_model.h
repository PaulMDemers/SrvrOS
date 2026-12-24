/* Private display oracle. All storage and completions are local to this
 * process. Neither a CPU readback nor a translation acknowledgement
 * updates the simulated display's copy of a cache line. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL) || defined(SRVROS_AIR71_SCANOUT)
#error Pro display evidence is restricted to the hosted model
#endif

enum { DEV_LINE=56, DEV_FENCE, DEV_STALE_DATA, DEV_TAIL, DEV_REPLAY,
       DEV_DELAY, DEV_STALL, DEV_WRONG_SEQUENCE, DEV_WRONG_SLOT,
       DEV_WRONG_EPOCH, DEV_EXIT_STALL, DEV_FALLBACK_STALL, DEV_LATE_CHANGE,
       DEV_ENGINE_BUSY, DEV_ENGINE_DIRTY, DEV_LATE_DATA };
static unsigned fault_slot,fault_tile,fault_engine;
struct device_ticket {
    uint64_t epoch,sequence,source_version,target_version;
    unsigned from,to;
    /* Synthetic, per-slot five-engine requirements. Neither an event nor
     * TLB invalidation reports an engine cache flush or a reader drain. */
    unsigned flushed[2],retired[2];
};
static struct {
    uint32_t pixels[2][DESK_PAGES][1024];
    /* There is a single CPU producer and one back buffer at a time. */
    uint32_t queued[DESK_TILES][1024];
    uint64_t lines[DESK_TILES],version[2],epoch[2];
    struct device_ticket request,reply;
    unsigned blocked,accepted;
    bool pending,answered,injected;
} device;

static void device_seed(void) {
    assert(!device.pending && !reader_pins && memory_open);
    for(unsigned b=0;b<2;b++) {
        device.version[b]=device.epoch[b]=0;
        for(unsigned i=0;i<DESK_PAGES;i++)
            memcpy(device.pixels[b][i],model_page(b,i),4096);
    }
}

/* Snapshot each cache line at flush time. Publication is a different
 * operation. Preserve content of a line whose writeback was omitted. */
static void device_queue(unsigned b,unsigned page,const uint32_t *cpu) {
    assert(!device.pending && !(reader_pins&(1u<<b)) && !device.lines[page]);
    uint64_t lines=UINT64_MAX;
    if(mode==DEV_LINE && b==fault_slot && page==fault_tile) {
        unsigned line=(page==1399 || page==2799 || page==3999)?63:0;
        lines&=~(1ull<<line);
        device.injected=true;
    }
    device.lines[page]=lines;
    memcpy(device.queued[page],cpu,4096);
}
static void device_fence(void) {
    unsigned b=desk.front==0?1:0;
    assert(!device.pending && !(reader_pins&(1u<<b)) && dirty_count);
    if(mode==DEV_FENCE && b==fault_slot) {
        device.injected=true;
        return;
    }
    for(unsigned i=0;i<DESK_TILES;i++) {
        assert(!dirty[1-b][i]);
        if(!dirty[b][i] || (mode==MODEL_DIRTY && b==1 && i==2800))continue;
        uint64_t lines=device.lines[i];
        if(lines==UINT64_MAX)memcpy(device.pixels[b][i],device.queued[i],4096);
        else for(unsigned l=0;l<64;l++)
            if(lines&(1ull<<l))memcpy(device.pixels[b][i]+l*16,device.queued[i]+l*16,64);
        device.lines[i]=0;
        dirty[b][i]=false;
        --dirty_count;
        if(lines!=UINT64_MAX)visible=false;
    }
    device.version[b]=desk.sequence+1;
    device.epoch[b]=memory_epoch;
    if(b!=fault_slot)return;
    if(mode==DEV_STALE_DATA)device.pixels[b][2800][0]^=1;
    else if(mode==DEV_TAIL)device.pixels[b][DESK_PAGES-1][1023]^=1;
    else if(mode==DEV_REPLAY && desk.sequence>=2)device.version[b]-=2;
    else return;
    device.injected=true;
}

/* A complete simulated device read of all bands, including fetch
 * padding. Resolve physical identity via the independently cached vector. */
static bool device_image(unsigned b) {
    for(unsigned i=0;i<DESK_PAGES;i++) {
        uint32_t *p=resolve_tile(slots[b].translation[i]);
        if(!p || p!=model_page(b,i) || memcmp(device.pixels[b][i],p,4096))return false;
    }
    return true;
}
static unsigned pin(unsigned slot) {return slot<2?1u<<slot:0;}
static uint64_t version(unsigned slot) {return slot<2?device.version[slot]:0;}
static bool device_arm(void) {
    unsigned from=desk.front,to=desk.target;
    if(device.pending || reader_pins!=pin(from) || !pair_held(memory_epoch) ||
       !visible || dirty_count || !published || desk.sequence!=device.accepted+1ull ||
       (to<2 && (device.epoch[to]!=memory_epoch || version(to)!=desk.sequence ||
                 !device_image(to))))return false;
    device.request=(struct device_ticket){
        .epoch=memory_epoch,.sequence=desk.sequence,.source_version=version(from),
        .target_version=version(to),.from=from,.to=to,
        .flushed={INTEL_BDW_TLB_MASK,INTEL_BDW_TLB_MASK},
        .retired={INTEL_BDW_TLB_MASK,INTEL_BDW_TLB_MASK}
    };
    reader_pins|=pin(to);
    device.pending=true;
    device.answered=false;
    return true;
}

/* Simulated old-reader completion, independent of the flip-done bit.
 * Delay beyond two refreshes or suppress entirely, even when the
 * programmed and live surfaces already agree. */
static void device_progress(void) {
    const struct device_ticket *r=&device.request;
    if(!device.pending || device.answered || live!=programmed || live!=desk_gpu[r->to])return;
    bool selected=r->from==fault_slot;
    if(selected && ((mode==DEV_EXIT_STALL && r->to==DESK_ORIGINAL) ||
       (r->to<2 && (mode==DEV_STALL || mode==DEV_FALLBACK_STALL)))) {
        device.injected=true;
        return;
    }
    if(selected && mode==DEV_DELAY && (uint32_t)(frame-latch)<3) {
        device.injected=true;
        return;
    }
    device.reply=*r;
    for(unsigned b=0;b<2;b++) {
        device.reply.flushed[b]=model_flushed;
        device.reply.retired[b]=model_retired;
    }
    device.answered=true;
    if(!selected)return;
    if(mode==DEV_WRONG_SEQUENCE)--device.reply.sequence;
    else if(mode==DEV_WRONG_SLOT)device.reply.from^=1;
    else if(mode==DEV_WRONG_EPOCH)--device.reply.epoch;
    else if(mode==DEV_ENGINE_BUSY)device.reply.retired[fault_slot]&=~(1u<<fault_engine);
    else if(mode==DEV_ENGINE_DIRTY)device.reply.flushed[fault_slot]&=~(1u<<fault_engine);
    else if(mode==DEV_LATE_DATA && r->to<2)device.pixels[r->to][DESK_TILES-1][1023]^=1;
    else return;
    device.injected=true;
}

static bool device_ready(unsigned target) {
    const struct device_ticket *r=&device.request,*a=&device.reply;
    if(!device.pending || !device.answered || !pair_held(memory_epoch) ||
       r->epoch!=memory_epoch || r->sequence!=desk.sequence || r->from!=desk.front ||
       r->to!=target || desk.target!=target || live!=desk_gpu[target] || live!=programmed ||
       reader_pins!=(pin(r->from)|pin(target)) || r->source_version!=version(r->from) ||
       r->target_version!=version(target))return false;
    for(unsigned b=0;b<2;b++)
        if(a->flushed[b]!=r->flushed[b] || a->retired[b]!=r->retired[b] ||
           a->flushed[b]!=model_flushed || a->retired[b]!=model_retired)return false;
    return a->epoch==r->epoch && a->sequence==r->sequence && a->from==r->from &&
           a->to==r->to && a->source_version==r->source_version && a->target_version==r->target_version;
}
static bool desk_model_drained(unsigned target) {
    if(!device_ready(target)) {
        ++device.blocked;
        return false;
    }
    return true;
}
static bool desk_model_release(unsigned target) {
    if(mode==DEV_LATE_CHANGE && desk.front==fault_slot) {
        device.injected=true;
        --device.reply.source_version;
    }
    if(!device_ready(target) || (target<2 && !device_image(target)) ||
       (desk.front<2 && !device_image(desk.front)))return false;
    reader_pins=pin(target);
    device.pending=false;
    ++device.accepted;
    return true;
}
