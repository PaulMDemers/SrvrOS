/* Same early wake lease and read-only engine aliases as the census.
 * No reset writer, request/acknowledgement or authority transfer. */
static bool p121_controls_guard(void *ctx) {
    struct p121_wake *w=ctx;
    const struct intel_takeover_result *r=&w->controls;
    return w->lease.engine_epoch==r->epoch && r->borrow.active &&
        w->lease.dependents==&r->borrow && w->lease.borrows==1 &&
        w->completion.object==&w->completion && w->completion.complete &&
        w->completion.engine_epoch==r->epoch && p121_ring_verified &&
        p121_ring_held() && p121_held(w);
}
static bool p121_controls_sample(void *ctx,uint32_t out[6],unsigned *count) {
    static const unsigned offsets[]={0x20d0,0x120d0,0x1a0d0,0x1c0d0,0x220d0,0x941c};
    struct p121_wake *w=ctx;
    *count=0;
    if(!intel_gt_access_check(&w->lease))return false;
    for(unsigned i=0;i<INTEL_TAKEOVER_WORDS;i++) {
        unsigned page=i<5?P_ENGINE+i:P_RESET;
        if(!p121_controls_guard(w) || !p121_leaf(w,page) ||
           p121_pa(w,page)!=0xc0000000ull+(offsets[i]&~4095u))return false;
        out[i]=p121_load(page,offsets[i]);
        ++*count;
        if(out[i]==UINT32_MAX)return false;
    }
    return intel_gt_access_check(&w->lease);
}
static bool p121_controls_observe(struct p121_wake *w) {
    return !w->readers.drift && w->packets==2 && w->readers.samples==2 &&
        intel_takeover_observe(&w->controls,&w->lease,&w->completion,
            (struct intel_takeover_io){w,p121_controls_guard,p121_controls_sample,now});
}
static void p121_controls_report(const struct p121_wake *w) {
    const struct intel_takeover_result *r=&w->controls;
    console_printf("pro121-controls: batches=%u epoch=%u attempts=%u reads=%u reason=%u blocked=%u returned=%u stable=%u complete=%u quiet=%u busy=%u reserved=%u geometry=%u begin=%u end=%u writes=0 grant=0\n",
        (uint64_t)w->completion.batches,(uint64_t)r->epoch,(uint64_t)r->attempts,
        (uint64_t)r->reads,(uint64_t)r->reason,(uint64_t)r->blocked,(uint64_t)r->returned,
        (uint64_t)r->stable,(uint64_t)r->complete,(uint64_t)r->quiescent,
        (uint64_t)r->busy,(uint64_t)r->reserved,(uint64_t)r->geometry,
        r->begin_us?r->begin_us-w->lease.begin:0,r->end_us?r->end_us-w->lease.begin:0);
    for(unsigned n=0;n<2;n++) {
        const uint32_t *v=r->words[n];
        console_printf("pro121-controls: pass=%u count=%u rcs=%u vcs0=%u vecs=%u vcs1=%u bcs=%u gdrst=%u\n",
            (uint64_t)n,(uint64_t)r->counts[n],(uint64_t)v[0],(uint64_t)v[1],
            (uint64_t)v[2],(uint64_t)v[3],(uint64_t)v[4],(uint64_t)v[5]);
    }
}
