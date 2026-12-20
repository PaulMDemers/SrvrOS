/* Paired motion diagnostic only. Retain in RAM until the logger has drained.
 * No waits or presentation decisions originate in this observer. */
#include <srvros/scheduler_abi.h>
enum { RETRY_LIMIT=160 };
struct retry_shape {
    unsigned line,age,left,right,top,bottom,count,rows,bytes,cost;
};
struct retry_pair {
    struct retry_shape first,last;
    struct srv_sched_trace sleep,work,compose;
    uint64_t start;
    unsigned phase,gap,complete,merged,fit,original_fit;
};
struct retry_log {
    struct retry_pair pair[RETRY_LIMIT],*active;
    struct srv_sched_trace control,*running;
    unsigned count,dropped,bad;
    bool calibrated;
};
static struct retry_log retry_log;

static void retry_start(struct srv_sched_trace *s) {
    if(retry_log.running || srv_sched_trace(SRV_SCHED_TRACE_BEGIN,s))retry_log.bad++;
    else retry_log.running=s;
}
static void retry_stop(void) {
    struct srv_sched_trace *s=retry_log.running;
    if(!s || srv_sched_trace(SRV_SCHED_TRACE_END,s) || s->invalid ||
       s->version!=SRV_SCHED_TRACE_VERSION || s->end_us<s->start_us)retry_log.bad++;
    retry_log.running=NULL;
}
static void retry_sleep_begin(unsigned phase) {
    if(retry_log.active)retry_start(&retry_log.active->sleep);
    else if(phase==3 && !retry_log.calibrated) {
        retry_log.calibrated=true;
        retry_start(&retry_log.control);
    }
}
static void retry_sleep_end(long result) {
    if(!retry_log.running)return;
    retry_stop();
    if(result)retry_log.bad++;
    if(retry_log.active)retry_start(&retry_log.active->work);
}
static void retry_compose_begin(void) {
    if(!retry_log.active)return;
    retry_stop();
    retry_start(&retry_log.active->compose);
}
static void retry_compose_end(void) {
    if(retry_log.active)retry_stop();
}
static struct retry_shape retry_shape(const struct desk_damage *d,struct pro121_sample s) {
    struct retry_shape r={.left=2560,.line=s.line,.age=(unsigned)(s.now_us-s.sampled_us),.count=d->count};
    if(!s.coherent)retry_log.bad++;
    for(unsigned i=0;i<d->count;i++) {
        struct desk_rect p=desktop_output_rect(d->rects[i],2,2560,1600);
        if((unsigned)p.x<r.left)r.left=p.x;
        if((unsigned)(p.x+p.w)>r.right)r.right=p.x+p.w;
        r.rows+=p.h;
    }
    struct pro121_plan p=pro121_plan_damage(d,2,s.generation,s,50,0,true);
    r.top=p.top;r.bottom=p.bottom;r.bytes=p.bytes;r.cost=p.cost_us;
    return r;
}
static void retry_record(unsigned phase,unsigned kind,const struct desk_damage *damage,
                         struct pro121_sample sample,bool deferred,bool fit,long end) {
    struct retry_pair *p=retry_log.active;
    if(!p) {
        if(!deferred || kind!=2)return;
        if(retry_log.count==RETRY_LIMIT) {retry_log.dropped++;return;}
        p=retry_log.active=&retry_log.pair[retry_log.count];
        p->phase=phase;
        p->start=sample.sampled_us;
        p->first=retry_shape(damage,sample);
        return;
    }
    if(deferred || phase!=p->phase || sample.sampled_us<p->start ||
       end<=0 || (uint64_t)end<sample.now_us || retry_log.running)retry_log.bad++;
    p->last=retry_shape(damage,sample);
    p->merged=!!kind;
    p->fit=fit;
    p->gap=sample.sampled_us-p->start;
    p->complete=(uint64_t)end-p->start;
    struct pro121_plan old={.top=p->first.top,.bottom=p->first.bottom,.cost_us=p->first.cost};
    p->original_fit=sample.coherent && pro121_fits(old,sample.line,p->last.age);
    retry_log.active=NULL;
    retry_log.count++;
}
static void retry_report(void) {
    if(retry_log.running) {retry_stop();retry_log.bad++;}
    const struct srv_sched_trace *c=&retry_log.control;
    desk_log("pro121-retry-end: v=1 count=%u dropped=%u bad=%u pending=%u control=%u blocked=%u ready=%u\n",
        retry_log.count,retry_log.dropped,retry_log.bad,(unsigned)!!retry_log.active,
        (unsigned)(c->end_us-c->start_us),(unsigned)c->blocked_us,(unsigned)c->ready_us);
#ifdef SRVROS_PRO121_PHASE
    desk_log("pro121-phase-control: %llu %llu %llu %llu\n",
             (unsigned long long)c->start_us,(unsigned long long)c->end_us,
             (unsigned long long)c->start_tick,(unsigned long long)c->end_tick);
#endif
    for(unsigned i=0;i<retry_log.count;i++) {
        const struct retry_pair *p=&retry_log.pair[i];
#ifdef SRVROS_PRO121_PHASE
        desk_log("pro121-phase-pair: %u %llu %llu %llu %llu %llu\n",i,
                 (unsigned long long)p->start,(unsigned long long)p->sleep.start_tick,
                 (unsigned long long)p->sleep.end_tick,(unsigned long long)p->sleep.wake_tick,
                 (unsigned long long)p->sleep.wake_us);
#endif
        /* Relative microseconds fit in 32 bits within the 90 second trial. */
#define RETRY_SHAPE(s) (s).line,(s).age,(s).left,(s).right,(s).top,(s).bottom,(s).count,(s).rows,(s).bytes,(s).cost
#define RETRY_SPAN(s) (unsigned)((s).start_us-p->start),(unsigned)((s).end_us-p->start), \
        (unsigned)(s).blocked_us,(unsigned)(s).ready_us
        desk_log("pro121-retry: %u %u %u %u %u %u %u "
                 "%u %u %u %u %u %u %u %u %u %u "
                 "%u %u %u %u %u %u %u %u %u %u "
                 "%u %u %u %u %u %u %u %u %u %u %u %u\n",
                 i,p->phase,p->gap,p->complete,p->merged,p->fit,p->original_fit,
                 RETRY_SHAPE(p->first),RETRY_SHAPE(p->last),
                 RETRY_SPAN(p->sleep),RETRY_SPAN(p->work),RETRY_SPAN(p->compose));
#undef RETRY_SPAN
#undef RETRY_SHAPE
    }
}
