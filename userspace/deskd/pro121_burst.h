/* Diagnostic deskd only. No phase gating, extra sleep or user input. */
enum { BURST_COUNT=128 };
struct burst_point { long begin,line,end; };
struct burst_row {
    struct burst_point before,launch,after;
    long returned,ordered;
    uint64_t ready,dispatches;
};
static struct burst_row burst_rows[BURST_COUNT];
static struct srv_sched_trace burst_wait;
static unsigned burst_index,burst_logged;
static bool burst_pending;

static struct burst_point burst_point(void) {
    long begin=srv_monotonic_us();
    long line=blitrect(0x44534c31,0,0,0,NULL,0);
    long end=srv_monotonic_us();
    return (struct burst_point){begin,line,end};
}

static bool burst_begin(uint64_t ready) {
    if(burst_index==BURST_COUNT)return true;
    long now=srv_monotonic_us();
    if(now<=0 || (uint64_t)now<ready || burst_pending)return false;
    if((uint64_t)now-ready<1000000)return true;
    burst_rows[burst_index].before=burst_point();
    if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&burst_wait))return false;
    burst_pending=true;
    return true;
}

static bool burst_end(const struct desk_canvas *c,uint64_t w,uint64_t h,bool fenced) {
    if(!burst_pending)return true;
    burst_pending=false;
    if(srv_sched_trace(SRV_SCHED_TRACE_END,&burst_wait) || burst_wait.invalid ||
       fenced || w!=2560 || h!=1600 || !c->pixels || c->stride!=2560 ||
       c->width!=1280 || c->height!=800 || c->scale!=2)return false;
    struct burst_row *r=&burst_rows[burst_index];
    r->ready=burst_wait.ready_us;
    r->dispatches=burst_wait.dispatches;
    r->launch=burst_point();
    if(burst_index>=BURST_COUNT/2) {
        for(int y=320;y<1088;y+=96)
            if(blitrect(256,y,1056,96,c->pixels+y*c->stride+256,c->stride))return false;
    }
    r->returned=srv_monotonic_us();
    __asm__ volatile("mfence" ::: "memory");
    r->ordered=srv_monotonic_us();
    r->after=burst_point();
    ++burst_index;
    return true;
}

/* Drain after measurement. Keep the normal 64-slot UI queue bounded
 * and leave room for unrelated desktop messages. */
static void burst_report(void) {
    if(burst_index!=BURST_COUNT || burst_logged>BURST_COUNT)return;
    for(unsigned n=0;n<4;n++) {
        if(ui_logger && life_state(&ui_logger->logs[ui_logger->log_write].state)!=LIFE_IDLE)return;
        unsigned i=burst_logged++;
        if(i==BURST_COUNT) {
            desk_log("pro121-burst-end: controls=64 copies=64 strips=8 bytes=3244032 policy=observe\n");
            return;
        }
        const struct burst_row *p=&burst_rows[i];
        desk_log("pro121-burst: %u %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %llu %llu\n",
            i,p->before.begin,p->before.line,p->before.end,p->launch.begin,p->launch.line,
            p->launch.end,p->returned,p->ordered,p->after.begin,p->after.line,p->after.end,
            (unsigned long long)p->ready,(unsigned long long)p->dispatches);
    }
}
