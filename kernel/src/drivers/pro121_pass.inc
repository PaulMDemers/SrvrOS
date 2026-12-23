/* Only the paired single-CPU diagnostic. Record at the physical graphics
 * writer, so fills, pixels, scaled damage and partial strip writes count.
 * Keep raw evidence in RAM until after the desktop has exited. */
#include <srvros/bootlog.h>
#include "pro121_pass.h"
enum { PASS_MAX=8192, PASS_POLLS=8192 };
struct pass_write {
    struct upload_stamp a,b;
    uint32_t x,y,w,h,kind;
    uint64_t pid;
};
struct pass_stop {
    struct upload_stamp start,finish;
    unsigned count,polls,distance;
};
static struct {
    struct pass_write rows[PASS_MAX];
    struct pass_stop stop[16];
    uint64_t owner,begin,end;
    unsigned count,stops;
    bool control,active,waiting,failed,busy;
} trace121;

void pro121_pass_control(void) {trace121.control=true;}
static int pass_fail(void) {trace121.failed=true;return -1;}
static bool pass_sample(struct upload_stamp *s) {
    if(trace121.control) {
        s->begin=s->end=timer_monotonic_us();
        return s->begin!=0;
    }
    return upload.active && !upload.failed && upload_stamp(s);
}
#ifdef SRVROS_PRO121_LAUNCH
#include "pro121_launch.inc"
#endif
void pro121_pass_unmute(void) {
#ifdef SRVROS_PRO121_LAUNCH
    if(guard121.active)pass_fail();
#endif
    if(trace121.active)pass_fail();
}
int pro121_pass_write(uint64_t pid,unsigned kind,uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
#ifdef SRVROS_PRO121_LAUNCH
    if(!guard121.active)return 0;
    if(trace121.failed || trace121.waiting || trace121.busy ||
       !console_framebuffer_muted_by(pid) || !launch_strip(pid,kind,x,y,w,h))return pass_fail();
    struct pass_write *p=&guard121.scratch;
    if(trace121.active) {
        if(trace121.count<PASS_MAX)p=&trace121.rows[trace121.count++];
        else guard121.truncated=true;
    }
    int token=p==&guard121.scratch ? 2 : 1;
#else
#ifdef SRVROS_PRO121_WIDE
    if(!trace121.active || !w || !h)return 0;
#else
    if(!trace121.active || !w || !h || x>=1312 || y>=1088 ||
       x+w<=256 || y+h<=320)return 0;
#endif
    if(trace121.failed || trace121.waiting || trace121.busy || trace121.count==PASS_MAX ||
       !console_framebuffer_muted_by(trace121.owner))return pass_fail();
    struct pass_write *p=&trace121.rows[trace121.count++];
    int token=1;
#endif
    trace121.busy=true;
    p->pid=pid;p->kind=kind;p->x=x;p->y=y;p->w=w;p->h=h;
    if(!pass_sample(&p->a))return pass_fail();
    return token;
}
bool pro121_pass_done(int token,bool ok) {
    if(token<0)return false;
    if(!token)return ok;
    if(!trace121.busy)return false;
#ifdef SRVROS_PRO121_LAUNCH
    struct pass_write *p=token==2 ? &guard121.scratch : &trace121.rows[trace121.count-1];
    if(!ok || !pass_sample(&p->b) || !launch_finish(p))pass_fail();
#else
    struct pass_write *p=&trace121.rows[trace121.count-1];
    if(!ok || !pass_sample(&p->b) || p->b.begin<p->a.end)pass_fail();
#endif
    trace121.busy=false;
    return !trace121.failed;
}

/* Each poll returns to userspace before yielding. Neither a root switch
 * nor a graphics access scope spans the wait. No interrupt changes. */
int pro121_pass_command(uint64_t pid,unsigned cmd) {
    if(!pid || trace121.failed || trace121.busy ||
       (!trace121.control && (!upload.active || upload.failed ||
        vmm_current_address_space()!=upload.a.cr3 || !upload_mode())))return pass_fail();
#ifdef SRVROS_PRO121_LAUNCH
    if(cmd==5 && !trace121.owner && console_framebuffer_muted_by(pid)) {
        trace121.owner=pid;
        guard121.begin=guard121.previous=timer_monotonic_us();
        guard121.active=true;
        return 0;
    }
    if(!guard121.active || pid!=trace121.owner || launch_pending || guard121.remaining)
        return pass_fail();
    /* One empty control request declares 1..16 nonempty uploads.
     * No reset between retries, strips, or rectangles of a presentation. */
    if(guard121.left)return pass_fail();
    if(cmd>=17 && cmd<=32 && launch_boundary()) {
        guard121.left=cmd-16;
        guard121.spent=0;
        guard121.updates++;
        return 0;
    }
    if(cmd==6 && trace121.end && launch_boundary()) {
        guard121.end=timer_monotonic_us();
        guard121.active=false;
        return 0;
    }
    if(cmd==2 && !trace121.begin && launch_boundary()) {
#else
    if(cmd==2 && !trace121.owner) {
#endif
        trace121.begin=timer_monotonic_us();
        trace121.owner=pid;
        trace121.active=true;
        return 0;
    }
    if(trace121.end || !trace121.active || trace121.owner!=pid)return pass_fail();
    if(cmd==4 && trace121.stops==16 && !trace121.waiting) {
        trace121.active=false;
        trace121.end=timer_monotonic_us();
        return 0;
    }
    if(cmd!=3 || trace121.stops>=16)return pass_fail();
    struct pass_stop *s=&trace121.stop[trace121.stops];
    trace121.waiting=true;
    if(++s->polls>PASS_POLLS)return pass_fail();
    struct upload_stamp t={0};
    if(!pass_sample(&t))return pass_fail();
    if(!trace121.control && (t.frame!=t.after || t.end-t.begin>50))return 1;
    if(!s->start.begin) {
        s->start=t;
        s->count=trace121.count;
        if(!trace121.control)return 1;
    }
    if(t.end<s->start.begin || t.end-s->start.begin>45000 || trace121.count!=s->count)return pass_fail();
    if(!trace121.control && !(s->distance=pass_distance(&s->start,&t)))return 1;
    s->finish=t;
    trace121.waiting=false;
    trace121.stops++;
    return 0;
}

/* One atomic log row at a time. Never scroll the physical console for
 * thousands of chunk records or interleave them with other log writers. */
#ifdef SRVROS_PRO121_LAUNCH
/* Keep complete tag strings in the staged kernel for profile verification.
 * Reporting runs after measurement. */
__attribute__((noinline))
#endif
static void pass_emit(const char *tag,const uint64_t *v,unsigned n) {
    char row[384];unsigned len=0;
    while(*tag)row[len++]=*tag++;
    for(unsigned i=0;i<n;i++) {
        char buf[20];unsigned j=0;uint64_t x=v[i];
        do {buf[j++]='0'+x%10;x/=10;}while(x);
        row[len++]=' ';
        while(j)row[len++]=buf[--j];
    }
    row[len++]='\n';
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    for(unsigned i=0;i<len;i++)bootlog_putc(row[i]);
    if(flags&512)__asm__ volatile("sti":::"memory");
}
#define PASS_STAMP(s) (s).begin,(s).end,(s).line,(s).frame,(s).after
void pro121_pass_report(void) {
#ifdef SRVROS_PRO121_LAUNCH
    const uint64_t tiers[]={LAUNCH_ROWS,LAUNCH_PIXELS,LAUNCH_ORDER,LARGE_ROWS,LARGE_PIXELS,LARGE_ORDER,
                            EXTREME_ROWS,EXTREME_PIXELS,EXTREME_ORDER,
                            FOURTH_ROWS,FOURTH_PIXELS,FOURTH_ORDER};
    pass_emit("pro121-launch-four:",tiers,12);
    const uint64_t session[]={guard121.begin,guard121.end,guard121.active,
        guard121.remaining,guard121.truncated};
    pass_emit("pro121-guard:",session,5);
    const uint64_t shared[]={LAUNCH_US,guard121.updates,guard121.left};
    pass_emit("pro121-shared-wait:",shared,3);
    const uint64_t detail[]={guard121.count,guard121.dropped};
    pass_emit("pro121-rect-end:",detail,2);
    for(unsigned i=0;i<guard121.count;i++) {
        const struct launch_result *r=&guard121.results[i];
        const uint64_t row[]={i,r->first,r->x,r->y,r->w,r->h,r->action,r->attempt,
                              r->line,r->write_us,r->hits,r->unknown,r->wait_us,r->probe_us,
                              r->left,r->requested};
        pass_emit("pro121-rect:",row,16);
    }
    for(unsigned i=0;i<3;i++) {
        const struct launch_totals *t=&guard121.totals[i];
        const uint64_t row[]={i,t->attempts,t->rects,t->delays,t->limits,t->sizes,
            t->controls,t->strips,t->bytes,t->hits,t->unknown,t->stale,t->overrun,
            t->max_wait,t->max_write};
        pass_emit("pro121-coverage:",row,15);
    }
    const uint64_t launch[]={launch_count,launch_pending};
    pass_emit("pro121-launch-end:",launch,2);
    for(unsigned i=0;i<launch_count;i++) {
        const struct launch_attempt *r=&attempts121[i];
        const uint64_t fields[]={i,r->index,r->x,r->y,r->w,r->h,r->attempt,r->action,r->delay,PASS_STAMP(r->stamp),r->left};
        pass_emit("pro121-launch:",fields,15);
    }
#endif
    const uint64_t meta[]={trace121.control,trace121.owner,trace121.begin,trace121.end,
        trace121.count,trace121.stops,trace121.failed,trace121.busy,trace121.waiting,trace121.active};
    pass_emit("pro121-pass:",meta,10);
    for(unsigned i=0;i<trace121.stops;i++) {
        const struct pass_stop *s=&trace121.stop[i];
        const uint64_t row[]={6*(i+1),s->count,s->polls,s->distance,PASS_STAMP(s->start),PASS_STAMP(s->finish)};
        pass_emit("pro121-stop:",row,14);
    }
    for(unsigned i=0;i<trace121.count;i++) {
        const struct pass_write *p=&trace121.rows[i];
        const uint64_t row[]={i,p->pid,p->kind,p->x,p->y,p->w,p->h,PASS_STAMP(p->a),PASS_STAMP(p->b)};
        pass_emit("pro121-write:",row,17);
    }
}
#undef PASS_STAMP
