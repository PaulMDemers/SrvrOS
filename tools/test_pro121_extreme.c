/* Host-only oracle. Use the paired desktop retry loop, kernel delay
 * calculation, diagnostic tier selector and strip classifier with a synthetic clock.
 * The optional fourth tier exists only in this host fixture. */
#define SRVROS_PRO121_WIDE
#define SRVROS_PRO121_LAUNCH
#include "pro121_pass_fixture.h"

struct desk_rect {int x,y,w,h;};
static long now;
static unsigned initial,period,calls,allowance,duration,action,first,line,hits;
static bool oversize;
static long srv_monotonic_us(void) {return now;}
static void srv_yield(void) {now+=5;}
static struct upload_stamp probe(long t) {
    unsigned pos=initial+(t-100000)*537000ull/(period*5440ull);
    uint32_t frame=UINT32_MAX+pos/1646;
    return (struct upload_stamp){t,t,pos%1646,frame,frame};
}
static int blitrect(int x,int y,int w,int h,const uint32_t *pixels,unsigned stride) {
    assert(x==0 && pixels && stride==2560 && w>0 && h>0 && y>=0 && y+h<=1600);
    line=probe(now).line;
    unsigned budget=launch_budget(w,h);
    if(oversize && !budget && w*h<=1850000 && h<=1056)budget=3000;
    unsigned delay=budget ? launch_delay(y,h,line,budget) : 0;
    unsigned limit=budget==2400 ? allowance : LAUNCH_US;
    calls++;
    if(!budget)action=LAUNCH_SIZE;
    else if(!delay)action=LAUNCH_NOW;
    else if(calls>LAUNCH_TRIES || !launch_fits(now-100000+5,delay) ||
            (!oversize && now-100000+5+delay>limit))action=LAUNCH_LIMIT;
    else {
        if(calls==1)first=delay;
        guard121.requested+=delay;
        now+=5;
        return (int)delay;
    }
    int rows=16384/w;
    for(int top=0;top<h;top+=rows) {
        int bottom=top+rows<h ? top+rows : h;
        struct pass_write p={.y=y+top,.h=bottom-top,
            .a=probe(now+top*duration/h),.b=probe(now+(bottom*duration+h-1)/h)};
        int hit=launch_cross(&p);
        assert(hit>=0);
        hits+=hit;
    }
    return 0;
}
#include "../userspace/deskd/pro121_launch.h"

int main(int argc,char **argv) {
    int y,w,h;
    start();
    oversize=argc==2 && !strcmp(argv[1],"--oversize");
    assert(argc==1 || oversize);
    while(scanf("%d%d%d%u%u%u%u",&y,&w,&h,&initial,&period,&duration,&allowance)==7) {
        assert(w>=1 && w<=2560 && initial<1646 && period>=998 && period<=1002);
        assert((oversize || allowance>0) && allowance<=10000 && duration<=3000);
        guard121.spent=oversize ? LAUNCH_US-allowance : 0;
        guard121.requested=0;
        calls=first=hits=0;
        now=100000;
        uint32_t stub=0;
        struct launch_wait update={.left=1,.spent=guard121.spent};
        assert(!launch_rect(&update,(struct desk_rect){0,y,w,h},&stub,2560));
        printf("%u %u %u %ld %u %u\n",action,calls-1,first,now-100000,line,hits>0);
    }
    assert(feof(stdin));
}
