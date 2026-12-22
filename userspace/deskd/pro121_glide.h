/* Automatic test only. Real Help composition over a fixed damage envelope.
 * Only the cooperative profile can coalesce intermediate frames. */
enum { GLIDE_COUNT=96 };
struct glide_point { long begin,line,end; };
struct glide_row {
    int old_x,new_x;
    struct glide_point before,launch,after;
#ifdef SRVROS_PRO121_COOP
    struct glide_point request;
    unsigned observed;
#endif
    long returned,ordered;
};
static struct glide_row glide_rows[GLIDE_COUNT];
static unsigned glide_count,glide_logged;
static bool glide_resized;

static struct glide_point glide_sample(void) {
    long begin=srv_monotonic_us();
    long line=blitrect(0x44534c31,0,0,0,NULL,0);
    long end=srv_monotonic_us();
    return (struct glide_point){begin,line,end};
}

#ifdef SRVROS_PRO121_DISPATCH
#include "pro121_dispatch.h"
#ifdef SRVROS_PRO121_COOP
#include "pro121_coalesce.h"
static struct merge_state glide_merge;
static struct merge_record glide_delivery[GLIDE_COUNT];
static struct coop_stagger glide_stagger[GLIDE_COUNT],glide_gap[GLIDE_COUNT];
#endif
#endif

static bool glide_step(struct session *s,uint64_t ready) {
    if(glide_count==GLIDE_COUNT || s->damage.count)return false;
    long now=srv_monotonic_us();
    if(now<=0 || (uint64_t)now<ready+1000000)return false;
    struct desktop_window *w=desktop_window_at(&s->scene,0);
    if(!w || !w->pixels || w->application!=DESK_APP_HELP || w->maximized || w->minimized ||
       !session_client(s,0)->pid || session_client(s,0)->awaiting)return false;
#ifdef SRVROS_PRO121_DISPATCH
    if(!dispatch_started) {
        if(pthread_create(&dispatch_thread,NULL,dispatch_worker,NULL))return false;
        dispatch_started=true;
    }
#endif
    if(!glide_resized) {
        glide_resized=resize_apply(s,0,(struct desk_rect){128,160,506,376});
        return false;
    }
    /* Include the 6 x 8 logical shadow and all possible old positions. */
    int old=glide_count?glide_rows[glide_count-1].new_x:128;
    if(w->frame.x!=old || w->frame.y!=160 || w->frame.w!=506 || w->frame.h!=376)return false;
    int step=glide_count<32?2:glide_count<64?8:16;
    int phase=((glide_count%32+1)*step)%32;
    struct glide_row *r=&glide_rows[glide_count];
#ifdef SRVROS_PRO121_DISPATCH
    life_publish(&dispatch_generation,glide_count+1);
#endif
    r->old_x=old;
    w->frame.x=r->new_x=128+(phase>16?32-phase:phase);
    desk_damage_add(&s->damage,(struct desk_rect){128,160,528,384});
    return true;
}

static bool glide_present(struct present_frame *frame,uint64_t *bytes) {
    struct desk_canvas *c=frame->canvas;
    if(!c->pixels || c->scale!=2 || c->stride!=2560 || c->width!=1280 || c->height!=800 ||
       frame->scale!=2 || glide_count>=GLIDE_COUNT)return false;
    struct glide_row *r=&glide_rows[glide_count];
#ifdef SRVROS_PRO121_COOP
#ifdef SRVROS_PRO121_PASS
    if(!glide_count && blitrect(0x44534c32,0,0,0,NULL,0))return false;
#endif
    if(!coop_wait_from(&glide_stagger[glide_count],coop_phase_delay(glide_count),srv_monotonic_us(),768))return false;
#endif
    r->before=glide_sample();
    compose_frame_rect(frame,(struct desk_rect){128,160,528,384});
#ifdef SRVROS_PRO121_COOP
    r->request=glide_sample();
#else
    r->launch=glide_sample();
#endif
#ifdef SRVROS_PRO121_DISPATCH
    life_publish(&dispatch_count,glide_count+1);
    life_notify(&dispatch_event);
#ifdef SRVROS_PRO121_COOP
    /* The worker cannot block a copy. Always query again before drawing. */
    long start=srv_monotonic_us();
    long target=dispatch_offset(r->request.line);
    long gap=coop_copy_delay(glide_count,&r->request,target,start);
    if(!coop_wait_from(&glide_gap[glide_count],gap,start,coop_gap_cap(glide_count)))return false;
    r->observed=life_state(&dispatch_observed);
    r->launch=glide_sample();
#endif
#endif
#ifdef SRVROS_PRO121_COOP
    struct merge_record *out=&glide_delivery[glide_count];
    out->action=merge_decide(glide_count,glide_merge.pending,r->before,r->request,r->launch);
    if(!merge_submit(&glide_merge,out,glide_count,c->pixels,c->stride,bytes))return false;
    if(out->action!=MERGE_HOLD) {
        r->returned=srv_monotonic_us();
        __asm__ volatile("mfence" ::: "memory");
        r->ordered=srv_monotonic_us();
    }
#else
    for(int y=320;y<1088;y+=96)
        if(blitrect(256,y,1056,96,c->pixels+y*c->stride+256,c->stride))return false;
    r->returned=srv_monotonic_us();
    __asm__ volatile("mfence" ::: "memory");
    r->ordered=srv_monotonic_us();
    *bytes+=1056*768*4;
#endif
    r->after=glide_sample();
#ifdef SRVROS_PRO121_PASS
    /* Do not return the canvas to the event loop until the last strip
     * has been ordered and the entire stop has had a scanout opportunity. */
    if(coop_stop_move(glide_count)) {
        long start=srv_monotonic_us();
        for(unsigned poll=0;;poll++) {
            int state=blitrect(0x44534c33,0,0,0,NULL,0);
            if(!state)break;
            if(state!=1 || poll>=8191 || srv_monotonic_us()-start>45000)return false;
            srv_yield();
        }
        if(glide_count+1==GLIDE_COUNT && blitrect(0x44534c34,0,0,0,NULL,0))return false;
    }
#endif
    glide_count++;
    return true;
}

static void glide_report(void) {
    if(glide_count!=GLIDE_COUNT || glide_logged>GLIDE_COUNT)return;
#ifdef SRVROS_PRO121_DISPATCH
    if(!life_state(&dispatch_done) || !dispatch_join())return;
#endif
    for(unsigned n=0;n<4;n++) {
#ifdef SRVROS_PRO121_DISPATCH
#ifdef SRVROS_PRO121_COOP
        if(ui_logger && life_state(&ui_logger->logs[(ui_logger->log_write+4)%LIFE_LOG_SLOTS].state)!=LIFE_IDLE)return;
        if(ui_logger && life_state(&ui_logger->logs[(ui_logger->log_write+3)%LIFE_LOG_SLOTS].state)!=LIFE_IDLE)return;
        if(ui_logger && life_state(&ui_logger->logs[(ui_logger->log_write+2)%LIFE_LOG_SLOTS].state)!=LIFE_IDLE)return;
#endif
        if(ui_logger && life_state(&ui_logger->logs[(ui_logger->log_write+1)%LIFE_LOG_SLOTS].state)!=LIFE_IDLE)return;
#endif
        if(ui_logger && life_state(&ui_logger->logs[ui_logger->log_write].state)!=LIFE_IDLE)return;
        unsigned i=glide_logged++;
        if(i==GLIDE_COUNT) {
#ifdef SRVROS_PRO121_DISPATCH
#ifdef SRVROS_PRO121_COOP
            desk_log("pro121-coop-end: joined=1 yields=384 wait_us=1500 stagger=8 handoff=1 lead_us=80 stop_every=6 policy=coalesce\n");
#else
            desk_log("pro121-dispatch-end: joined=1 policy=observe\n");
#endif
#endif
#ifdef SRVROS_PRO121_COOP
#ifdef SRVROS_PRO121_PASS
            desk_log("pro121-pass-desktop: count=16 complete=1\n");
#endif
            desk_log("pro121-glide-end: count=96 max_hold=2 policy=coalesce\n");
#else
            desk_log("pro121-glide-end: count=96 strips=8 bytes=3244032 policy=observe\n");
#endif
            return;
        }
#ifdef SRVROS_PRO121_DISPATCH
#ifdef SRVROS_PRO121_COOP
        const struct merge_record *out=&glide_delivery[i];
        desk_log("pro121-merge: %u %u %u %u %u %u %u\n",i,out->action,out->strips,
                 out->pending,out->shown,out->repaired,out->interrupted);
        const struct coop_stagger *g=&glide_gap[i],*t=&glide_stagger[i];
        const struct glide_row *r=&glide_rows[i];
        desk_log("pro121-handoff: %u %ld %ld %ld %ld %ld %ld %u %u\n",i,
            r->request.begin,r->request.line,r->request.end,g->begin,g->last_start,g->end,
            g->yields,r->observed);
        desk_log("pro121-stagger: %u %ld %ld %ld %u\n",i,t->begin,t->last_start,t->end,t->yields);
#endif
        dispatch_log(i);
#endif
        const struct glide_row *p=&glide_rows[i];
        desk_log("pro121-glide: %u %d %d %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld\n",
            i,p->old_x,p->new_x,p->before.begin,p->before.line,p->before.end,
            p->launch.begin,p->launch.line,p->launch.end,p->returned,p->ordered,
            p->after.begin,p->after.line,p->after.end);
    }
}
