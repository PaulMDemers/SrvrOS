#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <srvros/scheduler_abi.h>

struct desk_rect { int x,y,w,h; };
struct desk_canvas { uint32_t *pixels; int width,height,stride,scale; };
static uint32_t pixels[1600*2560];
static long us=10000;
static unsigned pairs;
static long srv_monotonic_us(void) { return ++us; }
static int srv_sched_trace(int cmd,struct srv_sched_trace *s) {
    if(cmd==SRV_SCHED_TRACE_BEGIN) *s=(struct srv_sched_trace){.start_us=us};
    else { s->end_us=us;s->dispatches=1; }
    return 0;
}
static void point(long t) {
    long line=t*537/5440,frame=(line+46)/1646;
    printf(" %ld %ld %ld %ld %ld",t,t+1,line%1646,frame,frame);
}
static int blitrect(int x,int y,int w,int h,uint32_t *ptr,int stride) {
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=2560 && y+h<=1600);
    assert(ptr==pixels+y*2560+x && stride==2560);
    printf("pro121-blit: %u %d %d %d %d",pairs++,x,y,w,h);
    point(us+1);us+=200;point(us-2);puts("");
    return 0;
}
#define desk_log printf
#include "../userspace/deskd/pro121_copy.h"

int main(void) {
    struct copy_trial trial={0};
    struct desk_canvas c={pixels,1280,800,2560,2};
    puts("pro121-blit: v=1 active=1 valid=1 clean=1 count=66 dropped=0 writes=0 schedule=0");
    for(int i=0;i<66;i++) {
        if(i==33) {
            assert(copy_trial_begin(&trial) && !trial.pending);
            us+=4000000;
        }
        assert(copy_trial_begin(&trial) && trial.pending);
        us+=1000;
        assert(copy_trial_end(&trial,&c,2560,1600,false));
    }
    assert(pairs==66 && copy_trial_begin(&trial) && !trial.pending);
    trial=(struct copy_trial){0};
    assert(copy_trial_begin(&trial) && !copy_trial_end(&trial,&c,2560,1600,true));
    assert(copy_trial_begin(&trial) && !copy_trial_end(&trial,&c,1280,800,false));
    assert(pairs==66);
}
