/* Observe only. No HDA lease, command submission, invalidate or ownership
 * transfer. The same display exclusion and GT wake span every sample. */
static bool p121_completion_group(void *ctx,unsigned e,uint32_t *out) {
    struct p121_wake *w=ctx;
    if(e>=INTEL_ENGINE_COUNT || !intel_gt_access_check(&w->lease))return false;
#ifdef SRVROS_PRO121_TIMELINE
    if(!e && !w->completion.groups && !p121_stamp(w,0))return false;
#endif
    for(unsigned i=0;i<INTEL_ENGINE_WORDS;i++)
        out[i]=p121_load(P_ENGINE+e,intel_engine_offsets[i]);
    out[6]=p121_load(P_ENGINE+e,0x2d0);
    out[7]=p121_load(P_TLB,intel_completion_tlb[e]);
    return intel_gt_access_check(&w->lease);
}
static bool p121_context(void *ctx,uint32_t *out) {
    struct p121_wake *w=ctx;
    unsigned n=w->completion.contexts;
    if(n>=2 || !intel_gt_access_check(&w->lease))return false;
    for(unsigned i=0;i<INTEL_COMPLETION_CONTEXT;i++)
        out[i]=p121_load(P_ENGINE+(i<3?0:4),intel_completion_context[i]);
#ifdef SRVROS_PRO121_TIMELINE
    if(!p121_stamp(w,n+1))return false;
#endif
    return intel_gt_access_check(&w->lease);
}
static bool p121_readers(struct p121_wake *w,unsigned n) {
    struct p121_readers *r=&w->readers;
    if(n!=r->samples || n>=2 || !intel_gt_access_check(&w->lease))return false;
#ifdef SRVROS_PRO121_HELD
    if(!survey_point(2+n))return false;
#endif
    /* Same fixed GPU capability chain verified in private_requester. */
    if(pci_read_config32(w->g->a->common.gpu,0xa4)!=0x03060013)return false;
    r->tp[n]=pci_read_config32(w->g->a->common.gpu,0xa8);
    if(r->tp[n]&~0x100u)return false;
    r->sa[n]=p121_load(P_SA,P121_SA_STATUS);
    if(r->sa[n]!=0)return false;
    for(unsigned p=0;p<3;p++) {
        if(!intel_gt_access_check(&w->lease))return false;
        uint32_t *v=r->plane[n][p];
        for(unsigned j=0;j<INTEL_READER_WORDS;j++) {
            v[j]=p121_load(P_PIPE+p,intel_reader_offsets[j]);
            if(v[j]==UINT32_MAX)return false;
            if(n && v[j]!=r->plane[0][p][j])r->changed|=1u<<p;
        }
        if(v[0]>>31)r->primary|=1u<<p;
        if(v[5]&63)r->cursor|=1u<<p;
        if(v[8]>>31)r->sprite|=1u<<p;
        if(((v[1]^v[2])|(v[3]^v[4])|(v[6]^v[7])|(v[9]^v[10])|(v[11]^v[12]))&0xfffff000u)
            r->mismatch|=1u<<p;
    }
    if(!intel_gt_access_check(&w->lease))return false;
    r->samples++;
    return true;
}
#ifdef SRVROS_PRO121_CONTROLS
static bool p121_batch(void *ctx,uint32_t words[5][8],uint32_t context[6]) {
    for(unsigned e=0;e<INTEL_ENGINE_COUNT;e++)
        if(!p121_completion_group(ctx,e,words[e]))return false;
    return p121_context(ctx,context);
}
#endif
static void p121_completion(struct p121_wake *w) {
    struct intel_completion_result *c=&w->completion;
    if(!p121_readers(w,0))return;
    if(!intel_completion_observe(c,&w->lease,(struct intel_completion_io){
        w,p121_held,p121_completion_group,p121_context,now,
#ifdef SRVROS_PRO121_CONTROLS
        p121_batch
#else
        NULL
#endif
    }))return;
    for(unsigned n=0;n<2;n++)for(unsigned e=0;e<INTEL_ENGINE_COUNT;e++)
        for(unsigned j=0;j<INTEL_ENGINE_WORDS;j++)
            if(c->words[n][e][j]!=w->engines.words[n][e][j])w->readers.drift|=1u<<e;
    (void)p121_readers(w,1);
}
static void p121_completion_report(const struct p121_wake *w) {
    const struct intel_completion_result *c=&w->completion;
    const struct p121_readers *r=&w->readers;
    console_printf("pro121-retire: samples=%u reads=%u reason=%u complete=%u drift=%u open=%u retired=0 tlb_writes=0 sa_writes=0 grant=0\n",
        (uint64_t)r->samples,(uint64_t)c->reads,(uint64_t)c->reason,(uint64_t)c->complete,
        (uint64_t)r->drift,(uint64_t)INTEL_COMPLETION_OPEN);
    if(r->samples!=2 || !c->complete)return;
    console_printf("pro121-retire: primary=%u cursor=%u sprite=%u mismatch=%u changed=%u tp=%u,%u sa=%u,%u\n",
        (uint64_t)r->primary,(uint64_t)r->cursor,(uint64_t)r->sprite,(uint64_t)r->mismatch,
        (uint64_t)r->changed,(uint64_t)r->tp[0],(uint64_t)r->tp[1],(uint64_t)r->sa[0],(uint64_t)r->sa[1]);
    console_printf("pro121-retire: us=%u enabled=%u pending=%u flip=%u tlb=%u idle=%u\n",
        c->end_us-c->begin_us,(uint64_t)c->enabled,(uint64_t)c->pending,
        (uint64_t)c->flip_wait,(uint64_t)c->tlb_pending,(uint64_t)c->parser_idle);
    for(unsigned n=0;n<2;n++) {
        const uint32_t *v=c->context[n];
        console_printf("pro121-retire: pass=%u rcs=%u,%u,%u bcs=%u,%u,%u\n",
            (uint64_t)n,(uint64_t)v[0],(uint64_t)v[1],(uint64_t)v[2],
            (uint64_t)v[3],(uint64_t)v[4],(uint64_t)v[5]);
        for(unsigned e=0;e<INTEL_ENGINE_COUNT;e++)
            console_printf("pro121-retire: pass=%u engine=%u wait=%u reg=%u tlb=%u\n",
                (uint64_t)n,(uint64_t)e,(uint64_t)c->words[n][e][6],
                (uint64_t)intel_completion_tlb[e],(uint64_t)c->words[n][e][7]);
    }
}
