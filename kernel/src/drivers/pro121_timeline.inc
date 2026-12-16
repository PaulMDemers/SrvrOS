/* Only observe MSG_IDLE. The host compares actual sample times, never
 * treating a quiet CPU interval as evidence of GPU retirement. */
static bool p121_sample_idle(struct p121_wake *w,struct p121_stamp *s,uint64_t previous) {
    if(!p121_leaf(w,P_MSG) ||
       p121_pa(w,P_MSG)!=0xc0008000ull)return false;
    uint64_t t=now(w);
    if(t<w->lease.last || t<=w->lease.begin || t-w->lease.begin>200000)return false;
    s->start=t-w->lease.begin;
    if(s->start<=previous)return false;
    for(unsigned i=0;i<5;i++) {
        s->word[i]=p121_load(P_MSG,0x8000+4*i);
        if(s->word[i]==UINT32_MAX)return false;
    }
    uint64_t end=now(w);
    if(end<t || end-t>1000)return false;
    s->end=end-w->lease.begin;
    return true;
}
static bool p121_stamp(struct p121_wake *w,unsigned index) {
    if(index>=6 || index!=w->stamps ||
       !p121_sample_idle(w,&w->timeline[index],index?w->timeline[index-1].end:0))return false;
    w->stamps++;
    return true;
}
static bool p121_until(struct p121_wake *w,uint64_t target) {
    uint64_t last=w->lease.last;
    for(unsigned spin=0;spin<2000000;spin++) {
        uint64_t t=now(w);
        if(t<last || t-w->lease.begin>200000)return false;
        if(t-w->lease.begin>=target)return true;
        last=t;
        p121_pause(w);
    }
    return false;
}
static void p121_quiet(struct p121_wake *w) {
    if(w->stamps!=3 || !w->completion.complete || !w->completion.stable ||
       w->timeline[2].start-w->timeline[0].start>40000 ||
       w->lease.last-w->lease.begin>150000)return;
    for(unsigned i=0;i<3;i++) {
        if(i && !p121_until(w,w->timeline[3].start+
                            (w->timeline[i].start-w->timeline[0].start)))return;
        if(!intel_gt_access_check(&w->lease) || !p121_stamp(w,3+i) ||
           !intel_gt_access_check(&w->lease))return;
    }
    w->quiet_complete=true;
}
static void p121_timeline_report(const struct p121_wake *w) {
    console_printf("pro121-time: samples=%u complete=%u\n",(uint64_t)w->stamps,
                   (uint64_t)(w->quiet_complete && w->released && w->retired==P_COUNT));
    for(unsigned i=0;i<w->stamps;i++) {
        const struct p121_stamp *s=&w->timeline[i];
        console_printf("pro121-time: window=%u point=%u start_us=%u end_us=%u idle=%u,%u,%u,%u,%u\n",
            (uint64_t)(i/3),(uint64_t)(i%3),s->start,s->end,
            (uint64_t)s->word[0],(uint64_t)s->word[1],(uint64_t)s->word[2],
            (uint64_t)s->word[3],(uint64_t)s->word[4]);
    }
}

/* Open has just verified ACK and thread state. Capture before the first
 * census. Each interval ends with the same full check before sampling.
 * Only the number of additional checks in the 2.5 ms slot varies. */
static unsigned p121_extra(unsigned block,unsigned point) {
    if(!point)return 0;
    return ((point==1 || point==4) != (block!=0)) ? 2u : 0u;
}
static bool p121_guard_series(struct p121_wake *w,unsigned block) {
    if(block>1 || w->guard_count!=block*5 || w->lease.last-w->lease.begin>165000)return false;
    for(unsigned point=0;point<5;point++) {
        unsigned n=w->guard_count;
        uint64_t previous=point?w->guard_sample[n-1].end:0;
        if(point) {
            unsigned extra=p121_extra(block,point);
            for(unsigned j=0;j<extra;j++)if(!intel_gt_access_check(&w->lease))return false;
            if(extra) {
                uint64_t done=w->lease.last-w->lease.begin;
                if(done<=previous)return false;
                w->extra_us[n]=done-previous;
            }
            if(!p121_until(w,previous+2500))return false;
        }
        if(n && !intel_gt_access_check(&w->lease))return false;
        if(!p121_sample_idle(w,&w->guard_sample[n],previous))return false;
        w->guard_count++;
    }
    return intel_gt_access_check(&w->lease);
}
static void p121_guard_report(const struct p121_wake *w) {
    console_printf("pro121-guard: awake_us=%u samples=%u complete=%u slot_us=2500\n",
        w->awake_us,(uint64_t)w->guard_count,
        (uint64_t)(w->guard_complete && w->released && w->retired==P_COUNT));
    for(unsigned i=0;i<w->guard_count;i++) {
        const struct p121_stamp *s=&w->guard_sample[i];
        console_printf("pro121-guard: block=%u point=%u extra=%u extra_us=%u start_us=%u end_us=%u idle=%u,%u,%u,%u,%u\n",
            (uint64_t)(i/5),(uint64_t)(i%5),(uint64_t)p121_extra(i/5,i%5),w->extra_us[i],s->start,s->end,
            (uint64_t)s->word[0],(uint64_t)s->word[1],(uint64_t)s->word[2],
            (uint64_t)s->word[3],(uint64_t)s->word[4]);
    }
}
