/* Same kernel and desktop functions as the ordinary-blit diagnostic. */
#define SRVROS_PRO121_WIDE
#define SRVROS_PRO121_LAUNCH
#include "pro121_pass_fixture.h"
struct desk_rect {int x,y,w,h;};
static long clock_us,step;
static unsigned initial,calls,writes,mode;
static long srv_monotonic_us(void) {return clock_us;}
static void srv_yield(void) {clock_us+=step;}
static int blitrect(int x,int y,int w,int h,const uint32_t *pixels,unsigned stride) {
    assert(pixels && stride==2560);
    calls++;
    if(mode==1)return -1;
    if(mode==2)return 500;
    unsigned pos=initial+(unsigned)((clock_us-100000)*537/5440);
    unsigned frame=UINT32_MAX+pos/1646;
    sample=(struct upload_stamp){clock_us,clock_us+1,pos%1646,frame,frame};
    if(mode==3)sample.after++;
    int reply=pro121_launch_try(3,x,y,w,h);
    clock_us+=2;
    if(reply==0)writes++;
    return reply;
}
#include "../userspace/deskd/pro121_launch.h"
static void reset(unsigned line) {
    start();
    launch_count=launch_pending=0;
    mode=calls=writes=0;
    clock_us=100000;
    initial=line;sample.line=line;
    step=5;
}
static int run(unsigned y,unsigned w,unsigned h) {
    static uint32_t unused;
    return launch_rect((struct desk_rect){256,(int)y,(int)w,(int)h},&unused,2560);
}
static void faults(void) {
    reset(320);assert(pro121_launch_try(4,0,320,1152,768)<0);
    reset(320);trace121.waiting=true;assert(pro121_launch_try(3,0,320,1152,768)<0);
    reset(320);assert(pro121_launch_try(3,0,320,1152,768)>0);
    assert(pro121_launch_try(3,1,320,1152,768)<0);
    reset(320);assert(pro121_launch_try(3,0,320,1152,768)>0);
    trace121.count++;assert(pro121_launch_try(3,0,320,1152,768)<0);
    reset(320);launch_count=LAUNCH_MAX;assert(run(320,1152,768)<0 && !writes);
    reset(320);assert(run(320,1300,768)==0 && calls==1 && attempts121[0].action==LAUNCH_SIZE);
    reset(320);assert(run(0,1000,850)==0 && attempts121[0].action==LAUNCH_SIZE);
    reset(320);mode=1;assert(run(320,1152,768)<0 && calls==1 && !writes);
    reset(320);mode=2;assert(run(320,1152,768)<0 && calls==9 && !writes);
    reset(320);mode=3;assert(run(320,1152,768)==0 && calls==9 && writes==1);
    assert(attempts121[8].action==LAUNCH_LIMIT);
    reset(320);step=0;assert(run(320,1152,768)==0 && calls==9 && writes==1);
    reset(320);step=16700;assert(run(320,1152,768)==0 && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT);
    reset(320);step=-1;assert(run(320,1152,768)<0 && writes==0);
    reset(320);trace121.control=true;assert(run(320,1152,768)==0 && calls==2 && writes==1);
    assert(attempts121[0].action==LAUNCH_EXERCISE && attempts121[1].action==LAUNCH_CONTROL);
}
int main(void) {
    faults();
    const unsigned geometry[][2]={{0,800},{44,36},{320,768},{800,800},{1599,1}};
    for(unsigned i=0;i<5;i++)for(unsigned line=0;line<1646;line++) {
        unsigned y=geometry[i][0],h=geometry[i][1];
        reset(line);
        assert(!run(y,1152,h) && writes==1 && !launch_pending && calls<=3);
        unsigned final=attempts121[launch_count-1].stamp.line;
        assert(attempts121[launch_count-1].action==LAUNCH_NOW);
        assert(clock_us<=110005);
        for(unsigned n=0;n<=155;n++) {
            unsigned pos=(final+n)%1646;
            assert(pos<y || pos>=y+h);
        }
    }
    unsigned y,w,h,line,expected,n=0,waited=0;
    while(scanf("%u %u %u %u %u",&y,&w,&h,&line,&expected)==5) {
        reset(line);
        assert(!run(y,w,h) && writes==1 && !launch_pending);
        assert(attempts121[0].delay==expected);
        assert(attempts121[launch_count-1].action==LAUNCH_NOW);
        n++;waited+=calls>1;
    }
    assert(feof(stdin));
    printf("PASS 8230 phases, faults, replay=%u delayed=%u\n",n,waited);
}
