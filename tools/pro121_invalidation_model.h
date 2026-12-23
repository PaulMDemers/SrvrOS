/* All I/O is synthetic. The two prerequisites below are fixture inputs,
 * never derived from idle registers, a CPU fence or a posting read. */
#if !__STDC_HOSTED__ || !defined(SRVROS_PRO121_DESKTOP_MODEL)
#error Host invalidation fixture only
#endif
enum { MODEL_RUNS=2*DESK_BANDS };
struct model_sync {
    struct intel_ggtt_invalidate_source sa_source;
    struct intel_ggtt_invalidate sa;
    struct intel_bdw_tlb_source source[MODEL_RUNS];
    struct intel_bdw_tlb tlb[MODEL_RUNS];
    uint64_t origin,now,epoch,sequence,loans[2];
    unsigned run,sa_reads,sa_writes,flushed,retired;
    bool restoring,verified;
};
/* Two sessions, one publication and one restoration each. Never recycle
 * a descriptor or the result of a failed request. */
static struct model_sync transactions[4];
static unsigned stall_run=5,stall_engine=4;

static bool sync_guard(const struct model_sync *r) {
    return r && r->sequence && r->sequence<=4 && r==&transactions[r->sequence-1] &&
           r->sequence==desk.invalidations && r->epoch==memory_epoch &&
           r->loans[0]==slots[0].loan_id && r->loans[1]==slots[1].loan_id &&
           r->restoring==published && pending_translation && !r->verified &&
           engines_ready() && r->flushed==model_flushed && r->retired==model_retired &&
           !revoked && !desk.fault && !live && !programmed && visible && !dirty_count &&
           memory_layout();
}
static uint64_t sync_now(void *ctx) {
    struct model_sync *r=ctx;
    return ++r->now;
}
static bool sa_guard(void *ctx,const struct intel_ggtt_invalidate_source *s) {
    struct model_sync *r=ctx;
    return sync_guard(r) && s==&r->sa_source && s->consumer==&r->sa &&
           s->binding.lifetime==slots && s->binding.epoch==memory_epoch &&
           s->binding.sequence==desk.invalidations && s->binding.root==root;
}
static bool sa_read(void *ctx,uint32_t reg,uint32_t *out) {
    struct model_sync *r=ctx;
    if(!sync_guard(r) || reg!=INTEL_GGTT_INVALIDATE_REGISTER ||
       r->sa_reads!=r->sa_writes || r->sa_reads>1)return false;
    if(r->sa_writes && mode==MODEL_SA_POST)return false;
    ++r->sa_reads;
    *out=0;
    return true;
}
static enum intel_gt_write sa_write(void *ctx,uint32_t reg,uint32_t value) {
    struct model_sync *r=ctx;
    if(!sync_guard(r) || reg!=INTEL_GGTT_INVALIDATE_REGISTER || value!=1 ||
       r->sa_reads!=1 || r->sa_writes)return GT_WRITE_NONE;
    pair_interrupt(MODEL_PAIR_SA);
    if(!sync_guard(r))return GT_WRITE_NONE;
    ++r->sa_writes;
    return mode==MODEL_SA_WRITE?GT_WRITE_UNCERTAIN:GT_WRITE_DONE;
}

static bool engine_guard(struct model_sync *r,const struct intel_bdw_tlb_source *s) {
    if(!sync_guard(r) || !r->sa.complete || r->run>=MODEL_RUNS ||
       s!=&r->source[r->run] || s->consumer!=&r->tlb[r->run])return false;
    unsigned b=r->run/DESK_BANDS,n=r->run%DESK_BANDS;
    const struct intel_bdw_tlb_binding *a=&s->binding;
    return a->owner==&desk && a->provider==r && a->lifetime==&slots[b].loan &&
           a->epoch==memory_epoch && a->root==root && a->sequence==r->sequence*MODEL_RUNS+r->run &&
           a->physical==desk.band_pa[b][n] && a->pages==desk.bands[b][n].pages &&
           a->first==span(b).first+n*pages[0] && a->prepare_begin==r->origin;
}
static bool prerequisite(void *ctx,const struct intel_bdw_tlb_source *s,struct intel_bdw_tlb_proof *p) {
    struct model_sync *r=ctx;
    if(!engine_guard(r,s))return false;
    *p=(struct intel_bdw_tlb_proof){s,&desk,r,s->binding.lifetime,r->epoch,s->binding.sequence,
        root,r->now,INTEL_BDW_TLB_MASK,r->flushed,r->retired};
    return true;
}
static bool engine_read(void *ctx,unsigned e,uint32_t reg,uint32_t *out) {
    struct model_sync *r=ctx;
    if(e>=INTEL_BDW_TLB_ENGINES || reg!=intel_bdw_tlb_registers[e] ||
       !engine_guard(r,&r->source[r->run]))return false;
    struct intel_bdw_tlb *t=&r->tlb[r->run];
    *out=0;
    if(!(t->requested_mask&(1u<<e)))return true;
    /* First poll pending, then a fresh self-clear unless deliberately stuck. */
    if(t->polls[e]==1 || (mode==MODEL_STUCK && r->restoring &&
       r->run==stall_run && e==stall_engine)) {
        *out=1;
        return true;
    }
    unsigned b=r->run/DESK_BANDS,n=r->run%DESK_BANDS;
    for(unsigned j=0;j<pages[n];j++) {
        unsigned i=n*pages[0]+j;
        if(mode==MODEL_ENGINE_STALE && r->restoring && b==0 && i==4000 && e==3)continue;
        engine_cache[e][b][i]=*memory_word(b,i);
    }
    return true;
}
static enum intel_gt_write engine_write(void *ctx,unsigned e,uint32_t reg,uint32_t value) {
    struct model_sync *r=ctx;
    if(e>=INTEL_BDW_TLB_ENGINES || reg!=intel_bdw_tlb_registers[e] || value!=1 ||
       !engine_guard(r,&r->source[r->run]))return GT_WRITE_NONE;
    if(r->run==3 && e==2)pair_interrupt(MODEL_PAIR_ENGINE);
    if(!sync_guard(r))return GT_WRITE_NONE;
    if(mode==MODEL_PROOF_LOST && r->run==4 && e==1)model_retired&=~1u;
    if(mode==MODEL_CACHE_DRIFT && r->restoring && r->run==3 && e==2)cache_sample.pat^=6;
    return GT_WRITE_DONE;
}
static void engine_pause(void *ctx) {
    struct model_sync *r=ctx;
    if(mode==MODEL_EXPIRED && r->run==MODEL_RUNS-1)
        r->now=r->origin+INTEL_BDW_TLB_PREPARE_US;
}

static bool invalidate_pair(struct model_sync *r) {
    if(r->sequence)return false;
    r->sequence=desk.invalidations;
    r->epoch=memory_epoch;
    r->restoring=published;
    r->loans[0]=slots[0].loan_id;
    r->loans[1]=slots[1].loan_id;
    r->flushed=model_flushed;
    r->retired=model_retired;
    if(!sync_guard(r))return false;
    /* Each transaction shares one bounded synthetic clock across all runs. */
    uint64_t start=r->origin=r->now=1;
    r->sa_source=(struct intel_ggtt_invalidate_source){.object=&r->sa_source,.binding={
        .owner=&desk,.provider=r,.lifetime=slots,.root=root,.epoch=r->epoch,.sequence=r->sequence,
        .mmio=MODEL_MMIO,.mmio_bytes=MODEL_MMIO_BYTES,.vendor=0x8086,.device=DESK_DEVICE,
        .prepare_begin=start,.gt_begin=start,.hda_begin=start,.outer_begin=start}};
    struct intel_ggtt_invalidate_io sa_io={r,sa_guard,sa_read,sa_write,sync_now};
    if(!intel_ggtt_invalidate_run(&r->sa,&r->sa_source,sa_io) || !sync_guard(r))return false;

    /* Independently model System Agent cache contents. A zero posting
     * read alone cannot decide whether a stale translation survived. */
    for(unsigned b=0;b<2;b++)for(unsigned i=0;i<DESK_PAGES;i++) {
        if((mode==MODEL_STALE_TRANSLATION && published && b==1 && i==DESK_PAGES-1) ||
           (mode==MODEL_SA_STALE && !published && b==0 && !i))continue;
        slots[b].translation[i]=*memory_word(b,i);
    }

    /* One protocol exercise per contiguous run, never a claim that hardware
     * requires six requests per engine. The MMIO offsets are data only. */
    for(;r->run<MODEL_RUNS;r->run++) {
        unsigned b=r->run/DESK_BANDS,n=r->run%DESK_BANDS;
        uint32_t first=span(b).first+n*pages[0];
        struct intel_bdw_tlb_source *s=&r->source[r->run];
        s->object=s;
        s->binding=(struct intel_bdw_tlb_binding){
            .owner=&desk,.provider=r,.lifetime=&slots[b].loan,.epoch=r->epoch,
            .sequence=r->sequence*MODEL_RUNS+r->run,.root=root,.physical=pa[b][n],
            .aperture_bytes=MODEL_APERTURE*4096ull,.fence_end=MODEL_FENCE*4096ull,
            .prepare_begin=start,.gt_begin=start,.hda_begin=start,.outer_begin=start,
            .vendor=0x8086,.device=DESK_DEVICE,.first=first,.pages=pages[n],
            .graphics_end=(uint64_t)(first+pages[n])*4096};
        struct intel_bdw_tlb_io io={r,prerequisite,engine_read,engine_write,sync_now,engine_pause};
        if(!intel_bdw_tlb_invalidate(&r->tlb[r->run],s,io))return false;
    }
    if(!sync_guard(r))return false;
    for(unsigned b=0;b<2;b++)for(unsigned i=0;i<DESK_PAGES;i++) {
        uint64_t expected=desk_entry(b,i,!published);
        if(*memory_word(b,i)!=expected || slots[b].translation[i]!=expected)return false;
        for(unsigned e=0;e<INTEL_BDW_TLB_ENGINES;e++)
            if(engine_cache[e][b][i]!=expected)return false;
    }
    r->verified=true;
    return true;
}
