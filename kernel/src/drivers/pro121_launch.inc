/* Diagnostic only. A positive reply is a delay hint before a completely
 * new blit syscall. It is only possible before the first physical write. */
enum { LAUNCH_NOW, LAUNCH_WAIT, LAUNCH_LIMIT, LAUNCH_SIZE, LAUNCH_CONTROL, LAUNCH_EXERCISE };
enum { LAUNCH_MAX=1536, LAUNCH_US=10000, LAUNCH_TRIES=8 };
/* Keep the original reservation on already qualified sizes. */
enum {
    LAUNCH_ROWS=832, LAUNCH_PIXELS=960000, LAUNCH_ORDER=1650,
    LARGE_ROWS=912, LARGE_PIXELS=1150000, LARGE_ORDER=1800,
    EXTREME_ROWS=1040, EXTREME_PIXELS=1600000, EXTREME_ORDER=2400,
    FOURTH_ROWS=1056, FOURTH_PIXELS=1850000, FOURTH_ORDER=3000
};
static unsigned launch_budget(unsigned w,unsigned h) {
    if(h<=LAUNCH_ROWS && w*h<=LAUNCH_PIXELS)return LAUNCH_ORDER;
    if(h<=LARGE_ROWS && w*h<=LARGE_PIXELS)return LARGE_ORDER;
    if(h<=EXTREME_ROWS && w*h<=EXTREME_PIXELS)return EXTREME_ORDER;
    if(h<=FOURTH_ROWS && w*h<=FOURTH_PIXELS)return FOURTH_ORDER;
    return 0;
}
struct launch_attempt {
    struct upload_stamp stamp;
    unsigned index,x,y,w,h,attempt,action,delay,left;
};
static struct launch_attempt attempts121[LAUNCH_MAX];
static unsigned launch_count,launch_pending;

/* The live transaction never borrows a slot from the evidence buffers.
 * Three disjoint intervals: startup, detailed sweep, sustained dragging. */
struct launch_totals {
    uint64_t attempts,rects,delays,limits,sizes,controls,strips,bytes;
    uint64_t hits,unknown,stale,overrun,max_wait,max_write;
};
/* One completed physical rectangle per desktop upload. Keep the log
 * independent of both the detailed sample and the retry transaction. */
struct launch_result {
    uint64_t first,write_us,wait_us,probe_us;
    unsigned x,y,w,h,action,attempt,line,hits,unknown,left,requested;
};
static struct {
    bool active,truncated;
    uint64_t begin,end,first,previous;
    struct launch_attempt live;
    unsigned remaining; /* rows in the current copy */
    unsigned updates,left,requested; /* copies left and current copy hints */
    uint64_t spent; /* completed copies, excluding their write times */
    struct pass_write scratch;
    struct launch_totals totals[3];
    struct launch_result results[LAUNCH_MAX];
    unsigned count,dropped;
    uint64_t prior_hits,prior_unknown;
} guard121;
static struct launch_totals *launch_totals(void) {
    return &guard121.totals[trace121.active ? 1 : trace121.end ? 2 : 0];
}
static bool launch_boundary(void) {
    return guard121.active && !guard121.left && !launch_pending && !guard121.remaining && !trace121.busy &&
           !trace121.waiting && console_framebuffer_muted_by(trace121.owner);
}

/* Classify a closed strip bracket on the circular 1646-line scanout.
 * Unknown clocks, rollover during a probe and long spans get no credit. */
static int launch_cross(const struct pass_write *p) {
    const struct upload_stamp *a=&p->a,*b=&p->b;
    if(a->frame!=a->after || b->frame!=b->after || b->frame-a->frame>1 ||
       a->end-a->begin>50 || b->end-b->begin>50 || b->end-a->begin>=16000)return -1;
    unsigned n=(b->line+1646-a->line)%1646;
    uint64_t low=b->begin-a->end,high=b->end-a->begin;
    if((n && (n-1)*5440ull*998>(high+1)*537000) ||
       (n+1)*5440ull*1002<(low ? low-1 : 0)*537000)return -1;
    return (a->line>=p->y && a->line<p->y+p->h) || (p->y+1646-a->line)%1646<=n;
}

static bool launch_strip(uint64_t pid,unsigned kind,uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    const struct launch_attempt *r=&guard121.live;
    if(!guard121.remaining || launch_pending || pid!=trace121.owner || kind!=3 ||
       x!=r->x || y!=r->y+r->h-guard121.remaining || w!=r->w)return false;
    unsigned rows=16384/r->w;
    return h==(rows<guard121.remaining ? rows : guard121.remaining);
}
static bool launch_finish(const struct pass_write *p) {
    const struct launch_attempt *r=&guard121.live;
    struct launch_totals *t=launch_totals();
    if(p->a.begin<guard121.previous || p->b.begin<p->a.end)return false;
    guard121.previous=p->b.end;
    t->strips++;
    t->bytes+=4ull*p->w*p->h;
    if(!trace121.control) {
        int cross=launch_cross(p);
        t->hits+=cross==1;
        t->unknown+=cross<0;
        if(guard121.remaining==r->h && r->action==LAUNCH_NOW &&
           (p->a.end-r->stamp.begin>20 || p->a.frame!=p->a.after ||
            (p->a.line+1646-r->stamp.line)%1646>3)) t->stale++;
    }
    guard121.remaining-=p->h;
    if(!guard121.remaining) {
        if(!guard121.left)return false;
        uint64_t us=p->b.end-r->stamp.begin+1;
        if(us>t->max_write)t->max_write=us;
        if(r->action==LAUNCH_NOW && us>launch_budget(r->w,r->h))t->overrun++;
        if(guard121.count<LAUNCH_MAX) {
            guard121.results[guard121.count++]=(struct launch_result){
                guard121.first,us,r->stamp.begin-guard121.first,r->stamp.end-r->stamp.begin,
                r->x,r->y,r->w,r->h,r->action,r->attempt,r->stamp.line,
                (unsigned)(t->hits-guard121.prior_hits),(unsigned)(t->unknown-guard121.prior_unknown),
                guard121.left,guard121.requested};
        } else guard121.dropped++;
        /* Charge a late wake in full. An early retry cannot refund a
         * requested wait. Time spent actually writing is not waiting. */
        uint64_t waited=r->stamp.begin-guard121.first;
        guard121.spent+=waited>guard121.requested ? waited : guard121.requested;
        guard121.left--;
        t->rects++;
    }
    return true;
}

/* Reserve through ordering, setup, and one line of quantization at the
 * shortest modeled line period. Keep eight more lines at each edge.
 * Some phases of taller updates exceed LAUNCH_US. Fall back promptly. */
static unsigned launch_delay(unsigned y,unsigned height,unsigned line,unsigned budget) {
    unsigned reserve=1+((budget+20)*537000+5440*998-1)/(5440*998);
    unsigned open=y+height+8;
    unsigned available=(y+1646-line)%1646;
    if((line<y || line>=open) && available>=reserve+8)return 0;
    unsigned lines=(open+1646-line)%1646;
    return ((lines+1)*5440ull*1002+536999)/537000;
}

static bool launch_fits(uint64_t elapsed,unsigned delay) {
    if(guard121.spent>=LAUNCH_US)return false;
    uint64_t available=LAUNCH_US-guard121.spent;
    uint64_t charged=elapsed>guard121.requested ? elapsed : guard121.requested;
    return charged<=available && delay<=available-charged;
}

int pro121_launch_try(uint64_t pid,uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    if(!guard121.active || !guard121.left)return pass_fail();
    if(pid!=trace121.owner || !console_framebuffer_muted_by(pid) || trace121.failed ||
       trace121.busy || trace121.waiting || guard121.remaining ||
       x>=2560 || y>=1600 || !w || !h || w>2560-x || h>1600-y)return pass_fail();
    if(!trace121.control && (!upload.active || upload.failed ||
       vmm_current_address_space()!=upload.a.cr3 || !upload_mode()))return pass_fail();
    struct launch_attempt *r=&guard121.live;
    if(launch_pending && (r->index!=trace121.count || r->x!=x || r->y!=y ||
                         r->w!=w || r->h!=h))return pass_fail();
    *r=(struct launch_attempt){.index=trace121.count,.x=x,.y=y,.w=w,.h=h,.attempt=launch_pending,.left=guard121.left};
    if(!pass_sample(&r->stamp) || r->stamp.begin<guard121.previous)return pass_fail();
    guard121.previous=r->stamp.end;
    if(!launch_pending) {
        guard121.first=r->stamp.begin;
        guard121.requested=0;
    }
    uint64_t elapsed=r->stamp.end-guard121.first;
    unsigned budget=launch_budget(w,h);
    if(trace121.control) {
        /* Exercise unwind, yielding and resubmission on Q35, with no
         * scanline reads or timing credit. */
        /* Two 6 ms hints never fit together, even with a frozen clock. */
        unsigned hint=guard121.left>1 || guard121.spent ? 6000 : 100;
        if(!launch_pending && launch_fits(elapsed,hint)) {
            r->delay=hint;
            r->action=LAUNCH_EXERCISE;
        } else r->action=LAUNCH_CONTROL;
    } else if(!budget) {
        r->action=LAUNCH_SIZE;
    } else {
        bool coherent=r->stamp.frame==r->stamp.after && r->stamp.end-r->stamp.begin<=5;
        unsigned delay=coherent ? launch_delay(y,h,r->stamp.line,budget) : 20;
        if(!delay)r->action=LAUNCH_NOW;
        else if(launch_pending==LAUNCH_TRIES || !launch_fits(elapsed,delay))
            r->action=LAUNCH_LIMIT;
        else { r->action=LAUNCH_WAIT;r->delay=delay; }
    }
    if(trace121.active) {
        if(launch_count<LAUNCH_MAX)attempts121[launch_count++]=*r;
        else guard121.truncated=true;
    }
    struct launch_totals *t=launch_totals();
    t->attempts++;
    if(r->delay) {
        t->delays++;
        guard121.requested+=r->delay;
    }
    else {
        t->limits+=r->action==LAUNCH_LIMIT;
        t->sizes+=r->action==LAUNCH_SIZE;
        t->controls+=r->action==LAUNCH_CONTROL;
        if(elapsed>t->max_wait)t->max_wait=elapsed;
        guard121.prior_hits=t->hits;
        guard121.prior_unknown=t->unknown;
        guard121.remaining=h;
    }
    launch_pending=r->delay ? launch_pending+1 : 0;
    return (int)r->delay;
}
