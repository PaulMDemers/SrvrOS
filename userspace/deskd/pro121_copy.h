/* Included only in the automatic Pro diagnostic desktop. No scanout control. */
struct copy_trial {
    unsigned count;
    bool pending;
    uint64_t next;
    struct srv_sched_trace wait;
};

static bool copy_trial_begin(struct copy_trial *trial) {
    long now=srv_monotonic_us();
    if(now<0)return false;
    if(trial->count>=24 || (uint64_t)now<trial->next)return true;
    trial->pending=true;
    return !srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&trial->wait);
}

static bool copy_trial_end(struct copy_trial *trial,const struct desk_canvas *c,
                           uint64_t width,uint64_t height,bool fenced) {
    if(!trial->pending)return true;
    trial->pending=false;
    struct srv_sched_trace *w=&trial->wait,copy={0};
    if(srv_sched_trace(SRV_SCHED_TRACE_END,w) || w->invalid || fenced ||
       width!=2560 || height!=1600 || !c->pixels || c->stride!=2560 ||
       c->scale!=2 || c->width!=1280 || c->height!=800)return false;
    /* Same physical regions and order as tools/pro121_scanline.py.
     * Recopy the already composed cursor region instead of drawing a cursor. */
    static const struct desk_rect rects[4][3]={
        {{1200,800,16,16},{1216,816,16,16},{1216,816,16,16}},
        {{0,0,16,16},{2544,1584,16,16},{2544,1584,16,16}},
        {{256,320,1024,768},{288,352,1024,768}},
        {{0,0,2560,1600}}
    };
    unsigned kind=trial->count%4,bytes=0;
    if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&copy))return false;
    long start=srv_monotonic_us();
    int result=0;
    for(unsigned i=0;i<3;i++) {
        struct desk_rect r=rects[kind][i];
        if(!r.w)break;
        result=blitrect(r.x,r.y,r.w,r.h,c->pixels+r.y*c->stride+r.x,c->stride);
        if(result)break;
        bytes+=r.w*r.h*4;
    }
    long returned=srv_monotonic_us();
    __asm__ volatile("mfence" ::: "memory");
    long ordered=srv_monotonic_us();
    long control=srv_monotonic_us();
    if(srv_sched_trace(SRV_SCHED_TRACE_END,&copy) || copy.invalid || result ||
       start<0 || returned<start || ordered<returned || control<ordered ||
       w->end_us<w->start_us || w->end_us>(uint64_t)start)return false;
    desk_log("pro121-copy: n=%u kind=%u bytes=%u start=%llu copy=%llu fence=%llu clock=%llu wait=%llu blocked=%llu ready=%llu max=%llu dispatch=%llu late=%llu copy_ready=%llu copy_dispatch=%llu\n",
        trial->count,kind,bytes,(unsigned long long)start,(unsigned long long)(returned-start),
        (unsigned long long)(ordered-returned),(unsigned long long)(control-ordered),
        (unsigned long long)(w->end_us-w->start_us),(unsigned long long)w->blocked_us,
        (unsigned long long)w->ready_us,(unsigned long long)w->max_ready_us,
        (unsigned long long)w->dispatches,(unsigned long long)w->late_ticks,
        (unsigned long long)copy.ready_us,(unsigned long long)copy.dispatches);
    trial->count++;
    trial->next=(uint64_t)control+350000;
    return true;
}
