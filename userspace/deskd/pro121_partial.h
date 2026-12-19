#ifndef DESKD_PRO121_PARTIAL_H
#define DESKD_PRO121_PARTIAL_H
/* RAM replay and paired Pro diagnostic only. No display register access here. */
#include "presentation.h"
#include <stdbool.h>

enum pro121_action { PRO121_EMPTY, PRO121_FALLBACK, PRO121_FITS, PRO121_RETRY };
struct pro121_sample {
    uint64_t generation, sampled_us, now_us;
    unsigned line;
    bool coherent;
};
struct pro121_plan {
    enum pro121_action action;
    unsigned top, bottom, cost_us;
    uint64_t bytes;
};

/* Session 000662dc6573df99-00. CPU-side maxima, never visibility bounds. */
enum {
    PRO121_SMALL_US=29, PRO121_WINDOW_US=1928,
    PRO121_DISPATCH_US=245, PRO121_LINES=1646, PRO121_AGE_US=50
};

/* Line time in microseconds is 5440/537. Reserve the full sampled line,
 * eight lines of prefetch and two lines after the previous scan. */
static inline bool pro121_fits(struct pro121_plan p,unsigned line,unsigned age_us) {
    unsigned gap=PRO121_LINES-(p.bottom-p.top);
    unsigned elapsed=(line+PRO121_LINES-p.bottom)%PRO121_LINES;
    if(elapsed<2 || elapsed+9>=gap)return false;
    return (uint64_t)(gap-elapsed-9)*5440 > ((uint64_t)p.cost_us+age_us)*537;
}

static inline bool pro121_valid_damage(const struct desk_damage *d) {
    if(!d || d->count>DESK_DAMAGE_MAX || d->width!=1280 || d->height!=800)return false;
    for(unsigned i=0;i<d->count;i++) {
        struct desk_rect r=d->rects[i];
        if(r.x<0 || r.y<0 || r.w<=0 || r.h<=0 ||
           r.x>1280-r.w || r.y>800-r.h)return false;
    }
    return true;
}

/* A retry is permitted only on an already scheduled opportunity. The
 * caller retains all damage, merges newer damage and samples anew. */
static inline struct pro121_plan pro121_plan_damage(const struct desk_damage *d,
        unsigned scale,uint64_t generation,struct pro121_sample sample,
        unsigned visibility_margin_us,unsigned next_us,bool retried) {
    struct pro121_plan p={.action=PRO121_FALLBACK,.top=1600};
    if(scale!=2 || !pro121_valid_damage(d))
        return p;
    if(!d->count)return (struct pro121_plan){.action=PRO121_EMPTY};
    if(!generation || !sample.coherent || sample.generation!=generation ||
       sample.line>=PRO121_LINES || sample.sampled_us>sample.now_us ||
       sample.now_us-sample.sampled_us>PRO121_AGE_US ||
       !visibility_margin_us || visibility_margin_us>17000)return p;

    unsigned rows=0;
    for(unsigned i=0;i<d->count;i++) {
        struct desk_rect r=d->rects[i];
        struct desk_rect out=desktop_output_rect(r,2,2560,1600);
        unsigned top=(unsigned)out.y & ~7u, bottom=(unsigned)(out.y+out.h+7) & ~7u;
        if(top<p.top)p.top=top;
        if(bottom>p.bottom)p.bottom=bottom;
        p.bytes+=(uint64_t)out.w*out.h*4;
        rows+=out.h;
    }
    /* Charge a whole small batch per call, plus the slower large-copy
     * rate and a separate narrow-row allowance. Round costs up. */
    const unsigned window_bytes=2*1024*768*4;
    p.cost_us=PRO121_DISPATCH_US+visibility_margin_us+d->count*PRO121_SMALL_US+
        (rows*PRO121_SMALL_US+47)/48+
        (unsigned)((p.bytes*PRO121_WINDOW_US+window_bytes-1)/window_bytes);
    if(p.bytes>=16384000 || p.top>=p.bottom)return p;
    unsigned age=(unsigned)(sample.now_us-sample.sampled_us);
    if(pro121_fits(p,sample.line,age))p.action=PRO121_FITS;
    else if(!retried && ((next_us && next_us<=1000) || next_us==10000)) {
        /* Predict both possible line phases for the existing next pass.
         * This prediction only permits deferral, never a subsequent copy. */
        unsigned delta=(age+next_us)*537;
        unsigned first=(sample.line+delta/5440)%PRO121_LINES;
        unsigned last=(sample.line+(delta+5439)/5440)%PRO121_LINES;
        if(pro121_fits(p,first,PRO121_AGE_US) && pro121_fits(p,last,PRO121_AGE_US))
            p.action=PRO121_RETRY;
    }
    return p;
}

/* Compose, sample and upload the whole batch or defer before its first store.
 * Pending regions remain owned by the caller until an entire pass succeeds. */
struct pro121_pending {
    struct desk_damage damage;
    bool retried;
};
struct pro121_opportunity {
    struct pro121_sample scan;
    unsigned next_us;
};
static inline int pro121_present_batch(struct pro121_pending *pending,uint64_t generation,
        const struct desktop_present_ops *ops,void *context,
        struct pro121_opportunity (*observe)(void *),unsigned margin_us,
        struct pro121_plan *plan) {
    struct desk_damage *d=&pending->damage;
    if(!pro121_valid_damage(d))return -1;
    if(!d->count) {
        *plan=(struct pro121_plan){.action=PRO121_EMPTY};
        return 0;
    }
    for(unsigned i=0;i<d->count;i++)ops->compose(context,d->rects[i]);
    struct pro121_opportunity o=observe(context);
    *plan=pro121_plan_damage(d,2,generation,o.scan,margin_us,o.next_us,pending->retried);
    if(plan->action==PRO121_RETRY) {
        pending->retried=true;
        return 0;
    }
    int failed=0;
    for(unsigned i=0;i<d->count;i++)
        if(ops->upload(context,d->rects[i]))failed=1;
    if(failed) {
        pending->retried=true;
        return -1;
    }
    pending->retried=false;
    d->count=0;
    return 0;
}
#endif
