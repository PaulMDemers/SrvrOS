/* Read-only timing worker. No image, GUI connection or logger ownership.
 * A release-published prefix supplies immutable launch samples. Only the
 * worker writes results. The UI consumes them after pthread_join. */
#include <time.h>
#ifdef SRVROS_PRO121_COOP
#include "pro121_coop.h"
static unsigned dispatch_observed;
#else
struct dispatch_row {
    long due,entered;
    unsigned sleeps,first,last;
    struct glide_point sample;
};
#endif
static struct dispatch_row dispatch_rows[GLIDE_COUNT];
static unsigned dispatch_event,dispatch_count,dispatch_generation,dispatch_stop,dispatch_done;
static pthread_t dispatch_thread;
static bool dispatch_started,dispatch_joined,dispatch_valid;

static long dispatch_offset(long line) {
    if(line<0 || line>=1646)return 2000; /* refused probe control, never a grant */
    if(line<157 || line>=1090)return 0;
    return ((1090-line)*5440+536)/537+250;
}

static void *dispatch_worker(void *unused) {
    (void)unused;
    for(unsigned i=0;i<GLIDE_COUNT;i++) {
        for(;;) {
            life_clear(&dispatch_event);
            if(life_state(&dispatch_stop))goto done;
            if(life_state(&dispatch_count)>i)break;
            life_wait(&dispatch_event);
        }
#ifdef SRVROS_PRO121_COOP
        const struct glide_point *p=&glide_rows[i].request;
#else
        const struct glide_point *p=&glide_rows[i].launch;
#endif
        long delay=dispatch_offset(p->line);
        if(!delay)continue;
        if(p->begin<=0 || p->begin>INT64_MAX-delay)goto done;
        struct dispatch_row *r=&dispatch_rows[i];
#ifdef SRVROS_PRO121_COOP
        if(delay>3500)continue;
        if(!coop_measure(r,p,delay,i+1,&dispatch_generation,&dispatch_stop))goto done;
        life_publish(&dispatch_observed,i+1);
#else
        r->due=p->begin+delay;
        r->entered=srv_monotonic_us();
        if(r->entered<p->end)goto done;
        long now=r->entered;
        while(now<r->due && r->sleeps<3) {
            struct timespec ts={.tv_sec=r->due/1000000,.tv_nsec=(r->due%1000000)*1000};
            if(clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&ts,NULL))goto done;
            r->sleeps++;
            now=srv_monotonic_us();
            if(now<r->entered || life_state(&dispatch_stop))goto done;
        }
        r->first=life_state(&dispatch_generation);
        r->sample=glide_sample();
        r->last=life_state(&dispatch_generation);
#endif
    }
    dispatch_valid=true;
done:
    life_publish(&dispatch_done,1);
    return NULL;
}

static bool dispatch_join(void) {
    if(!dispatch_started)return false;
    if(!dispatch_joined) {
        if(pthread_join(dispatch_thread,NULL))return false;
        dispatch_joined=true;
    }
    return dispatch_valid;
}

static void dispatch_log(unsigned i) {
    const struct dispatch_row *r=&dispatch_rows[i];
#ifdef SRVROS_PRO121_COOP
    if(r->due)coop_log(i,r);
#else
    if(r->due)desk_log("pro121-dispatch: %u %ld %ld %u %u %ld %ld %ld %u\n",
        i,r->due,r->entered,r->sleeps,r->first,r->sample.begin,r->sample.line,r->sample.end,r->last);
#endif
}
