#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <srvros/scheduler_abi.h>
struct desk_canvas {uint32_t *pixels; int width,height,stride,scale;};
static uint32_t pixels[2560*1600];
static unsigned probes, blits, logs;
static long now=2000000;
static long srv_monotonic_us(void){return now++;}
static int srv_sched_trace(int cmd,struct srv_sched_trace *s){(void)cmd;(void)s;return 0;}
static int blitrect(int x,int y,int w,int h,const uint32_t *p,int stride) {
    if(!p) { assert(x==0x44534c31 && !y && !w && !h && !stride);probes++;return 1090; }
    assert(x==256 && y==320+(int)(blits%8)*96 && w==1056 && h==96 && stride==2560);
    assert(p==pixels+2560*y+x);
    blits++;return 0;
}
static struct logger {unsigned log_write;struct {unsigned state;} logs[1];} logger,*ui_logger=&logger;
enum { LIFE_IDLE=0 };
static unsigned life_state(unsigned *state){return *state;}
#define desk_log(...) do {logs++;printf(__VA_ARGS__);} while(0)
#include "../userspace/deskd/pro121_burst.h"
int main(void){
    struct desk_canvas c={pixels,1280,800,2560,2};
    for(unsigned i=0;i<128;i++) {
        assert(burst_begin(1));burst_report();assert(!logs);
        assert(burst_end(&c,2560,1600,false));
        if(i==63)assert(!blits);
    }
    logger.logs[0].state=1;burst_report();assert(!logs);
    logger.logs[0].state=0;
    for(int j=0;j<40;j++){unsigned before=logs;burst_report();assert(logs-before<=4);}
    assert(logs==129 && blits==512 && probes==384);
    burst_index=0;
    assert(burst_begin(1) && !burst_end(&c,2560,1600,true));
    assert(burst_begin(1) && !burst_end(&c,2560,800,false));
    assert(blits==512);
}
