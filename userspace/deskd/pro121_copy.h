/* Automatic Pro diagnostic only. One unchanged-image probe after each
 * normal desktop wait. No timer, scanline decision or presentation change. */
enum { BAND_IDLE=8, BAND_WINDOW=9, BAND_FULL=16,
       BAND_PASS=BAND_IDLE+BAND_WINDOW+BAND_FULL, BAND_PASSES=2 };
struct band_record {
    uint64_t start,copy,fence,clock,wait,blocked,ready,max_ready,dispatch,late,
             copy_ready,copy_dispatch;
    unsigned bytes;
};
struct copy_trial {
    unsigned count;
    bool pending;
    uint64_t next;
    struct srv_sched_trace wait;
};

static bool copy_trial_begin(struct copy_trial *trial) {
    if(trial->count>=BAND_PASS*BAND_PASSES)return true;
    long now=srv_monotonic_us();
    if(now<0)return false;
    if((uint64_t)now<trial->next)return true;
    trial->pending=true;
    return !srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&trial->wait);
}

/* Keep overlap and original order within each strip of the frozen canvas. */
static unsigned band_rects(unsigned slot,struct desk_rect out[2]) {
    if(slot<BAND_IDLE)return 0;
    if(slot>=BAND_IDLE+BAND_WINDOW) {
        int y=(int)(slot-BAND_IDLE-BAND_WINDOW)*104;
        out[0]=(struct desk_rect){0,y,2560,y+104>1600?1600-y:104};
        return 1;
    }
    int top=320+(int)(slot-BAND_IDLE)*96;
    unsigned count=0;
    for(int i=0;i<2;i++) {
        int y=320+32*i,first=y>top?y:top,last=y+768<top+96?y+768:top+96;
        if(first<last)out[count++]=(struct desk_rect){256+32*i,first,1024,last-first};
    }
    return count;
}

static bool copy_trial_end(struct copy_trial *trial,const struct desk_canvas *c,
                           uint64_t width,uint64_t height,bool fenced) {
    static struct band_record records[BAND_PASS];
    if(!trial->pending)return true;
    trial->pending=false;
    struct srv_sched_trace *w=&trial->wait,copy={0};
    if(srv_sched_trace(SRV_SCHED_TRACE_END,w) || w->invalid || fenced ||
       width!=2560 || height!=1600 || !c->pixels || c->stride!=2560 ||
       c->scale!=2 || c->width!=1280 || c->height!=800)return false;
    unsigned slot=trial->count%BAND_PASS,bytes=0;
    struct desk_rect rects[2];
    unsigned count=band_rects(slot,rects);
    if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&copy))return false;
    long start=srv_monotonic_us();
    int result=0;
    for(unsigned i=0;i<count;i++) {
        struct desk_rect r=rects[i];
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
    records[slot]=(struct band_record){start,returned-start,ordered-returned,control-ordered,
        w->end_us-w->start_us,w->blocked_us,w->ready_us,w->max_ready_us,w->dispatches,
        w->late_ticks,copy.ready_us,copy.dispatches,bytes};
    trial->count++;
    if(slot+1==BAND_PASS) {
        /* Log only after the last consecutive sample in each burst. */
        for(unsigned i=0;i<BAND_PASS;i++) {
            const struct band_record *r=&records[i];
            desk_log("pro121-band: %u %u %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu\n",
                trial->count-BAND_PASS+i,r->bytes,(unsigned long long)r->start,
                (unsigned long long)r->copy,(unsigned long long)r->fence,
                (unsigned long long)r->clock,(unsigned long long)r->wait,
                (unsigned long long)r->blocked,(unsigned long long)r->ready,
                (unsigned long long)r->max_ready,(unsigned long long)r->dispatch,
                (unsigned long long)r->late,(unsigned long long)r->copy_ready,
                (unsigned long long)r->copy_dispatch);
        }
        trial->next=(uint64_t)control+4000000;
    }
    return true;
}
