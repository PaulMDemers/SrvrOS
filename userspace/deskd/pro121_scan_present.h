/* Only the paired automatic image. The ordinary one-tick wait is a
 * prediction for retry selection, never authority to present next time. */
#include "pro121_partial.h"

#ifdef SRVROS_PRO121_MOTION
#include "pro121_retry.h"
#endif
struct scan_trial {
#ifdef SRVROS_PRO121_MOTION
    struct pro121_sample sample;
#endif
    struct pro121_pending pending;
    struct present_frame *frame;
    uint64_t generation,begin;
    unsigned probes,fits,deferred,fallback,invalid,late,recovered,missed;
};
static void scan_compose(void *ctx,struct desk_rect r) {
    compose_frame_rect(((struct scan_trial *)ctx)->frame,r);
}
static int scan_upload(void *ctx,struct desk_rect r) {
    return upload_frame_rect(((struct scan_trial *)ctx)->frame,r);
}
static struct pro121_opportunity scan_observe(void *ctx) {
    struct scan_trial *t=ctx;
#ifdef SRVROS_PRO121_MOTION
    retry_compose_end();
#endif
    long begin=srv_monotonic_us();
    int line=blitrect(0x44534c31,0,0,0,NULL,0);
    long end=srv_monotonic_us();
    bool valid=line>=0 && line<PRO121_LINES && begin>0 && end>=begin && end-begin<=PRO121_AGE_US;
    if(!valid)t->invalid++;
    t->begin=begin;
    struct pro121_opportunity o={
        .scan={.generation=t->generation,.sampled_us=begin,.now_us=end,.line=line,.coherent=valid},
        .next_us=10000};
#ifdef SRVROS_PRO121_MOTION
    t->sample=o.scan;
#endif
    return o;
}
static int scan_present(struct scan_trial *t,struct present_frame *frame,
        const struct desk_damage *damage,uint64_t *bytes) {
    const struct desktop_present_ops ops={scan_compose,scan_upload};
    struct pro121_plan p;
    bool retry=t->pending.retried;
    t->pending.damage=*damage;
    t->frame=frame;
    t->generation++;
#ifdef SRVROS_PRO121_MOTION
    retry_compose_begin();
#endif
    int result=pro121_present_batch(&t->pending,t->generation,&ops,t,scan_observe,50,&p);
    t->frame=NULL;
    if(result)return result;
    if(p.action==PRO121_RETRY) {
        t->deferred++;
        return 0;
    }
    if(p.action==PRO121_FITS) {
        long end=srv_monotonic_us();
        t->fits++;
        if(retry)t->recovered++;
        if(end<=0 || (uint64_t)end-t->begin>p.cost_us)t->late++;
    } else {
        t->fallback++;
        if(retry)t->missed++;
    }
    /* Invalid samples return before the planner totals the payload. */
    for(unsigned i=0;i<damage->count;i++) {
        struct desk_rect r=damage->rects[i];
        *bytes+=(uint64_t)r.w*r.h*16;
    }
    return 0;
}
static void scan_report_trial(struct scan_trial *t) {
    desk_log("pro121-scan: probes=%u fits=%u deferred=%u fallback=%u invalid=%u late=%u pending=%u recovered=%u missed=%u\n",
        t->probes,t->fits,t->deferred,t->fallback,t->invalid,t->late,(unsigned)t->pending.retried,
        t->recovered,t->missed);
}
