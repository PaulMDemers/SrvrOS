/* Feed the motion-only compositor with deterministic samples in RAM. */
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <srvros/scheduler_abi.h>
#include "../userspace/deskd/pro121_partial.h"
#define SRVROS_PRO121_MOTION
#define desk_log printf
static long clock_us;
static int beam;
static bool armed;
static long srv_monotonic_us(void) {return clock_us;}
static long srv_sched_trace(unsigned op,struct srv_sched_trace *s) {
    if(op==SRV_SCHED_TRACE_BEGIN) {
        assert(!armed);
        *s=(struct srv_sched_trace){.version=1,.start_us=clock_us};
        armed=true;
    } else {
        assert(armed);
        armed=false;
        s->end_us=clock_us;
        if(s->end_us-s->start_us>=8000) {
            s->blocked_us=7800;
            s->ready_us=125;
        }
    }
    return 0;
}
static int blitrect(uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *pixels,uint64_t stride) {
    assert(x==0x44534c31 && !y && !w && !h && !pixels && !stride && !armed);
    clock_us+=5;
    return beam;
}
struct present_frame {unsigned uploads;};
static void compose_frame_rect(void *ctx,struct desk_rect r) {
    assert(ctx && r.w);
    clock_us+=1500;
}
static int upload_frame_rect(void *ctx,struct desk_rect r) {
    assert(r.w && !armed);
    ((struct present_frame *)ctx)->uploads++;
    clock_us+=1700;
    return 0;
}
#include "../userspace/deskd/pro121_scan_present.h"
#include "../userspace/deskd/pro121_motion.h"

int main(void) {
    assert(motion_phase(34000000)==4 && motion_prompt(4)[0]);
    struct scan_trial t={0};
    struct motion_trial m={.phase=4};
    struct present_frame frame={0};
    uint64_t bytes=0;
    retry_sleep_begin(3);
    clock_us+=8000;
    retry_sleep_end(0);
    for(unsigned i=0;i<3;i++) {
        struct desk_damage d={.width=1280,.height=800,.count=1,.rects={{32,64,784,593}}};
        beam=340;
        assert(!scan_present(&t,&frame,&d,&bytes) && t.pending.retried && frame.uploads==i);
        retry_record(4,2,&d,t.sample,true,false,0);
        motion_record(&m,2,&t,t.fallback,0,0,0);
        clock_us+=95;
        retry_sleep_begin(4);
        clock_us+=8000;
        retry_sleep_end(0);
        clock_us+=i==2?1650:400;
        if(i==1)d.rects[0].h+=12;
        beam=i==2?1450:1327;
        unsigned prior=t.fallback;
        assert(!scan_present(&t,&frame,&d,&bytes) && !t.pending.retried);
        retry_record(4,i==1?2:0,&d,t.sample,false,prior==t.fallback,clock_us);
        motion_record(&m,i==1?2:0,&t,prior,0,0,clock_us);
    }
    assert(!armed && frame.uploads==3 && t.recovered==1 && t.missed==2);
    m.phase=5;
    scan_report_trial(&t);
    motion_report(&m);
    retry_report();
    retry_log.count=RETRY_LIMIT;
    retry_record(4,2,NULL,t.sample,true,false,0);
    assert(!retry_log.active && retry_log.dropped==1);
    return 0;
}
