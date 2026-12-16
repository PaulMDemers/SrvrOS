/* Only observe MSG_IDLE. The host compares actual sample times, never
 * treating a quiet CPU interval as evidence of GPU retirement. */
static bool p121_stamp(struct p121_wake *w,unsigned index) {
    if(index>=6 || index!=w->stamps || !p121_leaf(w,P_MSG) ||
       p121_pa(w,P_MSG)!=0xc0008000ull)return false;
    struct p121_stamp *s=&w->timeline[index];
    uint64_t t=now(w);
    if(t<w->lease.last || t<=w->lease.begin || t-w->lease.begin>200000)return false;
    s->start=t-w->lease.begin;
    if(index && s->start<=w->timeline[index-1].end)return false;
    for(unsigned i=0;i<5;i++) {
        s->word[i]=p121_load(P_MSG,0x8000+4*i);
        if(s->word[i]==UINT32_MAX)return false;
    }
    uint64_t end=now(w);
    if(end<t || end-t>1000)return false;
    s->end=end-w->lease.begin;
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
