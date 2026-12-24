/* No new view. The traffic and TLB observers share the one strict-UC
 * read-only page in this recipe. Check uniqueness outside forcewake. */
static bool p121_pat_view(struct p121_wake *w,unsigned n) {
    struct p121_pat *p=&w->pat;
    if(n>1 || p->views!=n || w->maps!=P_COUNT || w->retired ||
       w->phase!=(n?8u:5u) || w->released!=(bool)n || !p121_irq_off() ||
       !p121_gt_guard(w->g) || p121_pa(w,P_TLB)!=P121_PAT_PAGE ||
       !p121_leaf(w,P_TLB) || !p121_pat_unique(w->g,p121_va(P_TLB)))return false;
    ++p->views;
    return true;
}

static bool p121_pat_guard(struct p121_wake *w,unsigned n) {
    const struct intel_gt_access *l=&w->lease;
    return w->phase==6 && !w->released && w->pat.views==1 &&
        w->readers.samples==2*n && w->packets==1+n && w->bcs_count==4 &&
        w->inherited!=P121_BLOCKED && w->observed && w->engines.complete &&
        w->engines.stable && !w->engines.pending && w->engines.samples==2 &&
        (!n || (w->completion.stable && !w->completion.pending && !w->completion.flip_wait &&
            !w->completion.tlb_pending && !w->readers.drift && w->controls.stable &&
            w->controls.complete && w->controls.returned && !w->controls.busy &&
            !w->controls.reserved && !w->controls.words[0][5])) &&
        l->object==l && l->state==GT_ACCESS_AWAKE && l->pinned && !l->reason &&
        !l->borrows && !l->dependents && l->writes==2 && l->write_attempts==2 &&
        display_access_pinned(&w->g->token) && p121_ring_verified && p121_ring_held() &&
        w->ring_serial==p121_ring_serial && p121_pat_survey(n) && p121_irq_off() &&
        p121_gt_live(w->g) && p121_pa(w,P_TLB)==P121_PAT_PAGE && p121_leaf(w,P_TLB);
}

static bool p121_pat_observe(struct p121_wake *w,unsigned n) {
    struct p121_pat *p=&w->pat;
    static const unsigned order[]={P121_PAT_LO,P121_PAT_HI,P121_PAT_HI,P121_PAT_LO};
    if(n>1 || p->refused || p->windows!=n || p->reads!=4*n ||
       !p121_pat_guard(w,n) || !intel_gt_access_check(&w->lease))goto refuse;
    uint64_t start=now(w);
    if(start<w->lease.last || start<=w->lease.begin || start-w->lease.begin>200000 ||
       (n && start<=p->end[0]))goto refuse;
    p->begin[n]=start;
    uint64_t last=start;
    for(unsigned i=0;i<4;i++) {
        if(!p121_pat_guard(w,n))goto refuse;
        uint64_t t=now(w);
        if(t<last || t-start>1000)goto refuse;
        last=t;
        uint32_t value=p121_load(P_TLB,order[i]);
        p->raw[n][i]=value;
        ++p->reads;
        if(value&0xc0c0c0c0u)goto refuse;
    }
    p->end[n]=now(w);
    if(p->end[n]<last || p->end[n]<=start || p->end[n]-start>1000 ||
       p->reads!=4*(n+1) || !p121_pat_agrees(p,n) ||
       !intel_gt_access_check(&w->lease) || !p121_pat_guard(w,n))goto refuse;
    ++p->windows;
    return true;
refuse:
    p->refused=true;
    return false;
}

static bool p121_pat_complete(const struct p121_wake *w) {
    const struct p121_pat *p=&w->pat;
    return !p->refused && p->views==2 && p->windows==2 && p->reads==8 &&
        p121_pat_agrees(p,0) && p121_pat_agrees(p,1) &&
        p->begin[0]>=w->engines.end_us && p->end[0]<=w->completion.begin_us &&
        p->begin[1]>=w->controls.end_us && p->end[1]<=w->lease.last;
}

static void p121_pat_report(const struct p121_wake *w) {
    const struct p121_pat *p=&w->pat;
    console_printf("pro121-pat: views=%u windows=%u reads=%u refused=%u complete=%u index=3 writes=0 grants=0\n",
        (uint64_t)p->views,(uint64_t)p->windows,(uint64_t)p->reads,(uint64_t)p->refused,
        (uint64_t)p121_pat_complete(w));
    for(unsigned n=0;n<p->windows;n++)
        console_printf("pro121-pat: n=%u begin=%u end=%u low=%u high=%u high2=%u low2=%u\n",
            (uint64_t)n,p->begin[n],p->end[n],(uint64_t)p->raw[n][0],(uint64_t)p->raw[n][1],
            (uint64_t)p->raw[n][2],(uint64_t)p->raw[n][3]);
}
