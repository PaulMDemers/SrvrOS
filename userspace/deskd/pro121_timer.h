/* Automatic Pro diagnostic only. The worker observes existing timer service.
 * It never touches the display, the GUI connection or the UI logger. */
#include <time.h>
enum { TIMER_SAMPLES=48, TIMER_LOAD_LIMIT=56, REPEAT_COPIES=16 };
#include "pro121_pair.h"
struct timer_row {
    uint64_t arm,fire;
    struct srv_sched_trace trace;
};
struct timer_trial {
    pthread_t thread;
    unsigned active,done,stop,loads;
    bool started,joined,valid;
    unsigned repeats;
    uint64_t begin[REPEAT_COPIES],end[REPEAT_COPIES];
    struct timer_row rows[TIMER_SAMPLES];
};

static void *timer_probe_thread(void *context) {
    struct timer_trial *t=context;
    for(unsigned i=0;i<TIMER_SAMPLES;i++) {
        if(life_state(&t->stop))goto out;
        if(i==TIMER_SAMPLES/2)life_publish(&t->active,1);
        struct timer_row *r=&t->rows[i];
        if(srv_sched_trace(SRV_SCHED_TRACE_BEGIN,&r->trace))goto out;
        long arm=srv_monotonic_us(),fire=-1;
        int error=arm<=0 || arm>INT64_MAX-1000;
        if(!error) {
            long due=arm+1000;
            /* Alternate absolute POSIX sleep and the earliest tick wake.
             * Recheck an early tick, never spin or catch up missed periods. */
            for(unsigned wait=0;wait<3;wait++) {
                if(i%2)error=srv_sleep_ticks(1)!=0;
                else {
                    struct timespec ts={.tv_sec=due/1000000,.tv_nsec=(due%1000000)*1000};
                    error=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&ts,NULL)!=0;
                }
                fire=srv_monotonic_us();
                if(error || fire<arm || fire>=due)break;
            }
            if(fire<due)error=1;
        }
        if(srv_sched_trace(SRV_SCHED_TRACE_END,&r->trace) || error || r->trace.invalid)goto out;
        r->arm=arm;r->fire=fire;
    }
    t->valid=true;
out:
    life_publish(&t->active,0);
    life_publish(&t->done,1);
    return NULL;
}

static bool timer_probe_pass(struct timer_trial *t,const struct desk_canvas *c,
                             uint64_t width,uint64_t height,bool fenced,uint64_t ready) {
    /* Separate workload after the original worker. One unchanged frame per
     * eligible desktop wake. Never change the wait or catch up missed passes. */
    if(t->joined) {
        unsigned i=t->repeats;
        int progress=pair_poll(i);
        if(progress<0)return false;
        if(!progress || i==REPEAT_COPIES)return true;
        long now=srv_monotonic_us();
        uint64_t previous=i?t->end[i-1]:ready;
        if(now<=0 || (uint64_t)now<previous)return false;
        if((uint64_t)now-previous<(i?300000u:2500000u))return true;
        if(fenced || width!=2560 || height!=1600 || !c->pixels || c->scale!=2 ||
           c->width!=1280 || c->height!=800 || c->stride!=2560)return false;
        if(!pair_submit(i))return false;
        now=srv_monotonic_us();
        if(now<=0)return false;
        t->begin[i]=(uint64_t)now;
        if(blitrect(0,0,2560,1600,c->pixels,c->stride))return false;
        long end=srv_monotonic_us();
        if(end<=now)return false;
        t->end[i]=(uint64_t)end;
        if(++t->repeats==REPEAT_COPIES) {
            for(unsigned j=0;j<REPEAT_COPIES;j++)
                desk_log("pro121-repeat: %u %llu %llu\n",j,
                         (unsigned long long)t->begin[j],(unsigned long long)t->end[j]);
            desk_log("pro121-repeat-end: frames=%u policy=unchanged\n",t->repeats);
        }
        return true;
    }
    if(!t->started) {
        long now=srv_monotonic_us();
        if(now<0 || (uint64_t)now<ready)return false;
        if((uint64_t)now-ready<1000000)return true;
        if(pthread_create(&t->thread,NULL,timer_probe_thread,t))return false;
        t->started=true;
        return true;
    }
    if(life_state(&t->done)) {
        t->joined=true;
        if(pthread_join(t->thread,NULL) || !t->valid || !t->loads)return false;
        for(unsigned i=0;i<TIMER_SAMPLES;i++) {
            const struct timer_row *r=&t->rows[i];
            const struct srv_sched_trace *s=&r->trace;
            desk_log("pro121-timer: %u %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu\n",
                i,(unsigned long long)r->arm,(unsigned long long)r->fire,
                (unsigned long long)s->start_us,(unsigned long long)s->end_us,
                (unsigned long long)s->blocked_us,(unsigned long long)s->ready_us,
                (unsigned long long)s->max_ready_us,(unsigned long long)s->dispatches,
                (unsigned long long)s->timeouts,(unsigned long long)s->late_ticks,
                (unsigned long long)s->wake_us,(unsigned long long)s->run_us,
                (unsigned long long)s->reason);
        }
        desk_log("pro121-timer-end: samples=%u loads=%u joined=1 schedule=0\n",TIMER_SAMPLES,t->loads);
        return true;
    }
    if(!life_state(&t->active))return true;
    if(t->loads>=TIMER_LOAD_LIMIT || fenced || width!=2560 || height!=1600 ||
       !c->pixels || c->scale!=2 || c->width!=1280 || c->height!=800 || c->stride!=2560)return false;
    /* A bounded sequence of unchanged 104-row strips after ordinary waits.
     * The timer does not trigger copies. Never alter the wait policy. */
    int y=(int)(t->loads%15)*104;
    if(blitrect(0,y,2560,104,c->pixels+y*c->stride,c->stride))return false;
    t->loads++;
    return true;
}
