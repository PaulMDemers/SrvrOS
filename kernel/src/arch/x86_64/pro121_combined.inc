/* Diagnostic CPU0 snapshots. No user pointers, paths or process IDs retained.
 * Thread-local publication timestamps follow a worker through a gate wait. */
enum { COMBINED_FRAMES=80, COMBINED_READS=16 };
#ifdef SRVROS_PRO121_FB250
struct pro121_slice { uint64_t active,since,checks,yields,minimum,maximum; };
#endif
#ifdef SRVROS_PRO121_SURFACE250
#include "pro121_surface.inc"
#endif
struct combined_frame {
    uint64_t start,end,held,depth,foreign_open,owner_call,points,scopes;
    struct combined_counts counters;
#ifdef SRVROS_PRO121_FB250
    struct pro121_slice slice;
#endif
};
struct combined_read {
    uint64_t ready,selected,entry,acquired,copied,returned,released,success,scopes;
};
static struct {
    struct combined_frame frames[COMBINED_FRAMES];
    struct combined_read reads[COMBINED_READS];
    uint64_t count,requests,invalid,scopes,worker;
} combined;

static void combined_request(const char *path) {
    static const char marker[]="/work/srvros-work/.workspace";
    struct thread *t=thread_at(current_thread);
    if(!combined.worker) {
        for(unsigned i=0;i<sizeof(marker);i++)if(path[i]!=marker[i])return;
        combined.worker=t->identity;
    }
    if(t->identity!=combined.worker)return;
    if(combined.requests==COMBINED_READS || t->combined_request) {
        combined.invalid++;return;
    }
    struct combined_read *r=&combined.reads[combined.requests++];
    t->combined_request=combined.requests;
    *r=(struct combined_read){t->open_ready,t->open_selected,t->order_open_at,
        t->combined_acquired,pro121_startup_stamp(),0,0,0,combined.scopes};
}
static void combined_return(unsigned success) {
    unsigned id=thread_at(current_thread)->combined_request;
    if(!id)return;
    struct combined_read *r=&combined.reads[id-1];
    r->returned=pro121_startup_stamp();
    r->success=success;
}
static void combined_release(void) {
    struct thread *t=thread_at(current_thread);
    if(!t->combined_request)return;
    combined.reads[t->combined_request-1].released=pro121_startup_stamp();
    t->combined_request=0;
}
unsigned pro121_frame_begin(unsigned held) {
    if(!order.active)return 0;
    struct thread *t=thread_at(current_thread);
    if(combined.count==COMBINED_FRAMES || t->combined_frame) {
        combined.invalid++;return 0;
    }
    struct combined_frame *f=&combined.frames[combined.count++];
    f->start=pro121_startup_stamp();
    f->counters=pro121_counts();
    f->held=held;f->depth=io_depth;f->scopes=combined.scopes;
    if(io_depth && io_owner!=current_thread) {
        struct thread *owner=thread_at(io_owner);
        f->owner_call=owner->io_syscall<256?owner->io_syscall:256;
        if(owner->io_syscall==SYS_OPEN_MODE || owner->io_syscall==SYS_OPEN)
            f->foreign_open=owner->order_open_at;
    }
#ifdef SRVROS_PRO121_FB250
    /* A fresh display-owner window only. Never shorten a nested storage
     * scope or start an independent clock on the synchronous fallback. */
    if(held && io_depth==1 && io_owner==current_thread && order.claim &&
       current_thread==order.slot && t->identity==order.identity &&
       t->io_syscall==SYS_GFX_BLIT_RECT && timer_reference_ready()) {
        f->slice.active=1;
        f->slice.since=timer_monotonic_us();
    }
#endif
    t->combined_frame=combined.count;
    return combined.count;
}
void pro121_frame_end(unsigned token,int64_t result) {
    if(!token)return;
    struct thread *t=thread_at(current_thread);
    struct combined_frame *f=&combined.frames[token-1];
    f->end=pro121_startup_stamp();
    if(result || token!=t->combined_frame || !f->start || f->end<=f->start)combined.invalid++;
    t->combined_frame=0;
}
static void combined_report(void) {
#ifdef SRVROS_PRO121_SURFACE250
    surface_report();
#endif
    console_printf("pro121-combined: 1 %u %u %u\n",combined.count,combined.requests,combined.invalid);
#ifdef SRVROS_PRO121_FB250
    console_printf("pro121-service: 1 250 4000 %u\n",combined.count);
#endif
    for(unsigned i=0;i<combined.requests;i++) {
        const struct combined_read *r=&combined.reads[i];
        console_printf("pro121-worker: %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,r->ready,r->selected,r->entry,r->acquired,r->copied,r->returned,
            r->released,r->success,r->scopes);
    }
    for(unsigned i=0;i<combined.count;i++) {
        const struct combined_frame *f=&combined.frames[i];
        console_printf("pro121-frame: %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,f->start,f->end,f->held,f->depth,f->foreign_open,f->owner_call,
            f->points,f->scopes,f->counters.halts,f->counters.wakes,f->counters.switches,f->counters.irqs);
#ifdef SRVROS_PRO121_FB250
        console_printf("pro121-slice: %u %u %u %u %u %u\n",(uint64_t)i,
            f->slice.active,f->slice.checks,f->slice.yields,f->slice.minimum,f->slice.maximum);
#endif
        pro121_frame_ticks(i,f->start,f->end);
    }
}
