/* Same kernel and desktop functions as the ordinary-blit diagnostic. */
#define SRVROS_PRO121_WIDE
#define SRVROS_PRO121_LAUNCH
#include "pro121_pass_fixture.h"
struct desk_rect {int x,y,w,h;};
static long clock_us,step;
static unsigned initial,calls,writes,mode,duration;
static long srv_monotonic_us(void) {return clock_us;}
static void srv_yield(void) {clock_us+=step;}
static int blitrect(int x,int y,int w,int h,const uint32_t *pixels,unsigned stride) {
    if(!pixels && !y && !w && !h && !stride && x>=0x44534c41 && x<=0x44534c50)
        return pro121_pass_command(3,x-0x44534c30);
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
    if(reply==0) {
        sample.begin=sample.end=clock_us;
        for(int row=0;row<h;row+=16384/w) {
            int n=h-row<16384/w?h-row:16384/w;
            int token=pro121_pass_write(3,3,x,y+row,w,n);
            if(duration) {
                unsigned offset=2+(duration-3)*(row+n)/h;
                unsigned delta=offset*537/5440;
                sample.begin=sample.end=clock_us-2+offset;
                sample.line=(pos+delta)%1646;
                sample.frame=sample.after=UINT32_MAX+(pos+delta)/1646;
            }
            assert(token>0 && pro121_pass_done(token,true));
        }
        writes++;
    }
    return reply;
}
#include "../userspace/deskd/pro121_launch.h"
static struct launch_wait update;
static void reset(unsigned line) {
    update=(struct launch_wait){0};
    start();
    duration=mode=calls=writes=0;
    clock_us=100000;
    initial=line;sample.line=line;
    step=5;
}
static int run(unsigned y,unsigned w,unsigned h) {
    static uint32_t unused;
    if(!update.left && launch_begin(&update,1))return -1;
    return launch_rect(&update,(struct desk_rect){256,(int)y,(int)w,(int)h},&unused,2560);
}
static void one(unsigned line) {
    reset(line);
    assert(!launch_begin(&update,1));
}
static void faults(void) {
    for(unsigned i=0;i<4;i++) {
        for(unsigned extra=0;extra<=1;extra++) {
            reset(1400);
            duration=(i==3 ? 3000 : i==2 ? 2400 : i ? 1800 : 1650)+extra;
            assert(!run(320,i==3 ? 1750 : i==2 ? 1538 : i ? 1260 : 1200,
                        i==3 ? 1056 : i==2 ? 1040 : i ? 912 : 800));
            assert(guard121.results[0].write_us==duration && !guard121.results[0].hits &&
                   !guard121.results[0].unknown && guard121.totals[1].overrun==extra);
        }
    }
    one(320);assert(pro121_launch_try(4,0,320,1152,768)<0);
    reset(320);trace121.waiting=true;assert(pro121_launch_try(3,0,320,1152,768)<0);
    one(320);assert(pro121_launch_try(3,0,320,1152,768)>0);
    assert(pro121_launch_try(3,1,320,1152,768)<0);
    one(320);assert(pro121_launch_try(3,0,320,1152,768)>0);
    trace121.count++;assert(pro121_launch_try(3,0,320,1152,768)<0);
    reset(320);assert(pro121_pass_command(3,6)<0);
    reset(320);assert(pro121_pass_command(3,5)<0);
    reset(320);assert(pro121_pass_write(3,3,256,320,1152,14)<0);
    one(1200);assert(!pro121_launch_try(3,256,320,1152,768));
    assert(pro121_pass_write(3,3,256,321,1152,14)<0);
    one(1200);assert(!pro121_launch_try(3,256,320,1152,768));
    trace121.stops=16;assert(pro121_pass_command(3,4)<0);
    one(320);trace121.stops=16;assert(pro121_launch_try(3,256,320,1152,768)>0);
    assert(pro121_pass_command(3,4)<0);
    reset(320);assert(run(320,1888,1028)==0 && calls==1 && attempts121[0].action==LAUNCH_SIZE);
    reset(320);assert(run(0,1000,1057)==0 && attempts121[0].action==LAUNCH_SIZE);
    reset(320);assert(run(320,1851,1000)==0 && attempts121[0].action==LAUNCH_SIZE);
    reset(320);assert(run(320,1000,1057)==0 && attempts121[0].action==LAUNCH_SIZE);
    reset(713);step=16700;assert(!run(86,1636,994) && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT && guard121.results[0].requested<=10000);
    reset(713);mode=3;assert(!run(86,1636,994) && calls==9 && writes==1);
    assert(attempts121[8].action==LAUNCH_LIMIT);
    reset(320);step=16700;assert(!run(320,1260,912) && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT);
    reset(320);mode=3;assert(!run(320,1260,912) && calls==9 && writes==1);
    assert(attempts121[8].action==LAUNCH_LIMIT);
    one(320);assert(pro121_launch_try(3,0,320,1260,912)>0);
    assert(pro121_launch_try(3,0,320,1259,912)<0);
    reset(550);step=16700;assert(!run(320,1630,980) && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT && guard121.results[0].wait_us==16702);
    reset(550);mode=3;assert(!run(320,1630,980) && calls==9 && writes==1);
    assert(attempts121[8].action==LAUNCH_LIMIT);
    one(550);assert(pro121_launch_try(3,0,320,1630,980)>0);
    assert(pro121_launch_try(3,0,320,1629,980)<0);
    reset(320);mode=1;assert(run(320,1152,768)<0 && calls==1 && !writes);
    reset(320);mode=2;assert(run(320,1152,768)<0 && calls==9 && !writes);
    reset(320);mode=3;assert(run(320,1152,768)==0 && calls==9 && writes==1);
    assert(attempts121[8].action==LAUNCH_LIMIT);
    reset(320);step=0;assert(run(320,1152,768)==0 && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT && update.yields==3072 &&
           guard121.spent==attempts121[0].delay);
    reset(320);step=16700;assert(run(320,1152,768)==0 && calls==2 && writes==1);
    assert(attempts121[1].action==LAUNCH_LIMIT);
    reset(320);step=-1;assert(run(320,1152,768)<0 && writes==0);
    reset(320);trace121.control=true;assert(run(320,1152,768)==0 && calls==2 && writes==1);
    assert(attempts121[0].action==LAUNCH_EXERCISE && attempts121[1].action==LAUNCH_CONTROL);
}
static void shared(void) {
    reset(320);
    assert(pro121_launch_try(3,0,320,1152,768)<0); /* no update */
    reset(320);
    assert(!launch_begin(&update,0) && !guard121.updates);
    assert(launch_begin(&update,17)<0 && !guard121.updates);
    assert(!launch_begin(&update,2));
    assert(launch_begin(&update,1)<0 && pro121_pass_command(3,17)<0);
    one(320);
    assert(pro121_launch_try(3,0,320,1152,768)>0 && pro121_pass_command(3,17)<0);
    one(1200);
    assert(!pro121_launch_try(3,0,320,1152,768) && pro121_pass_command(3,17)<0);
    reset(320);assert(!launch_begin(&update,2));
    assert(!run(320,1152,768) && guard121.left==1);
    assert(pro121_pass_command(3,17)<0); /* cannot renew between rectangles */

    /* Two short waits can share a frame. A third wait that fits its
     * own rectangle but exceeds their combined allowance must not run. */
    reset(320);
    assert(!launch_begin(&update,3));
    for(unsigned i=0;i<3;i++) {
        unsigned y=320+i*240;
        initial=(y+1646-(clock_us-100000)*537/5440)%1646;
        assert(!run(y,1152,i==2 ? 768 : 100));
    }
    assert(guard121.results[0].attempt==1 && guard121.results[1].attempt==1);
    assert(guard121.results[0].action==LAUNCH_NOW && guard121.results[1].action==LAUNCH_NOW);
    assert(guard121.results[2].action==LAUNCH_LIMIT && !guard121.results[2].requested);
    assert(guard121.spent==guard121.results[0].wait_us+guard121.results[1].wait_us);
    assert(launch_delay(800,768,800,1650)+guard121.spent>LAUNCH_US);
    assert(!update.left && !guard121.left && writes==3 && calls==5);

    /* Previous update 304. Use its measured 8,037 us first wait via
     * injected yields; the initial scanlines are synthetic. */
    reset(480);
    assert(!launch_begin(&update,6));
    step=8035;
    assert(!run(492,488,768));
    assert(guard121.spent==8037 && guard121.results[0].action==LAUNCH_NOW);
    initial=(1508+1646-(clock_us-100000)*537/5440)%1646;
    assert(!run(326,1024,768));
    initial=(1600+1646-(clock_us-100000)*537/5440)%1646;
    assert(launch_delay(104,96,1600,1650)>1963);
    assert(!run(104,96,96));
    assert(guard121.results[2].action==LAUNCH_LIMIT && !guard121.results[2].attempt);
    for(unsigned i=0;i<3;i++)assert(!run(1344,96,96));
    assert(writes==6 && !guard121.left && guard121.updates==1 && guard121.spent==8037);
    assert(!launch_begin(&update,1) && !guard121.spent && !update.spent && !update.yields);
    assert(!run(104,96,96) && writes==7 && guard121.updates==2);

    /* Prior 10,677 us late return. Recheck even after exhaustion.
     * The next conflicting clip must complete without another yield. */
    reset(260);step=10675;
    assert(!launch_begin(&update,2) && !run(320,1078,770));
    assert(guard121.spent==10677 && guard121.results[0].action==LAUNCH_NOW);
    initial=(320+1646-(clock_us-100000)*537/5440)%1646;
    assert(!run(320,1152,768) && guard121.results[1].action==LAUNCH_LIMIT &&
           guard121.results[1].requested==0 && update.yields==1 && writes==2);

    /* Two clips. The fourth-tier wait fits alone but cannot renew
     * a nearly exhausted shared allowance. */
    reset(480);step=8035;
    assert(!launch_begin(&update,2) && !run(492,488,768));
    assert(guard121.spent==8037);
    initial=(713+1646-(clock_us-100000)*537/5440)%1646;
    assert(launch_delay(86,994,713,3000)>1963);
    assert(!run(86,1636,994) && guard121.results[1].action==LAUNCH_LIMIT &&
           !guard121.results[1].requested && !guard121.left && writes==2);
    reset(320);trace121.control=true;
    assert(!launch_begin(&update,16));
    for(unsigned i=0;i<16;i++) {
        assert(!run(320,1152,768));
        assert(guard121.results[i].left==16-i && guard121.results[i].requested==(i ? 0 : 6000));
    }
    assert(writes==16 && calls==17 && update.left==0 && guard121.left==0);
    assert(!run(320,1152,768) && guard121.results[16].requested==100);
}
static void sustained(void) {
    reset(320);
    launch_count=LAUNCH_MAX-1;
    trace121.count=PASS_MAX-1;
    assert(!run(320,1152,768) && calls==2 && writes==1);
    assert(guard121.truncated && guard121.active && trace121.count==PASS_MAX &&
           launch_count==LAUNCH_MAX && guard121.totals[1].strips==55);
    trace121.stops=16;
    assert(!pro121_pass_command(3,4) && !trace121.active && guard121.active);
    for(unsigned i=0;i<2000;i++) {
        initial=(320+1646-((clock_us-100000)*537/5440)%1646)%1646;
        assert(!run(320,1152,768));
    }
    const struct launch_totals *t=&guard121.totals[2];
    assert(t->delays==2000 && t->rects==2000 && t->strips==110000 &&
           t->bytes==2000ull*1152*768*4 && !t->limits && !t->sizes && !t->hits);
    assert(launch_count==LAUNCH_MAX && trace121.count==PASS_MAX);
    assert(guard121.count==LAUNCH_MAX && guard121.dropped==2001-LAUNCH_MAX);
    assert(!pro121_pass_command(3,6) && !guard121.active);
    assert(run(320,1152,768)<0);
    reset(320);trace121.stops=16;assert(!pro121_pass_command(3,4));
    assert(run(320,1851,1000)==0 && guard121.totals[2].sizes==1 && guard121.totals[2].hits);
    assert(guard121.results[0].action==LAUNCH_SIZE && guard121.results[0].hits==1);
    assert(!run(320,1152,768) && guard121.results[1].action==LAUNCH_NOW &&
           guard121.results[1].attempt==1 && !guard121.results[1].hits);
    pro121_pass_unmute();assert(trace121.failed);
}
static void turns(void) {
    /* Replay the four Q35 displacements at every line with a stationary
     * strip clock. The phase sweep below also checks time-cap fallback. */
    const unsigned steps[][2]={{64,16},{96,24},{126,68},{120,88}};
    for(unsigned i=0;i<4;i++) {
        unsigned w=1024+2*steps[i][0],h=768+2*steps[i][1],hits=0;
        for(unsigned line=0;line<1646;line++) {
            reset(line);
            assert(!run(320,w,h) && writes==1 && guard121.count==1);
            const struct launch_result *r=guard121.results;
            assert(r->w==w && r->h==h && r->first==100000 && !r->unknown);
            assert(r->action==LAUNCH_NOW || r->action==LAUNCH_LIMIT);
            assert(!r->hits && r->probe_us==1);
            hits+=r->hits;
        }
        assert(!hits);
    }
}
int main(void) {
    faults();
    shared();
    sustained();
    turns();
    const unsigned geometry[][4]={{0,1200,800,0},{44,1152,36,0},{320,1152,768,0},
        {800,1152,800,0},{1599,1152,1,0},{320,1212,782,0},{320,1184,804,2},
        {320,1152,832,30},{768,1152,832,30},{0,1152,832,30},
        {320,1216,816,29},{320,1104,836,49},{320,1152,840,53},{320,1152,800,0},
        {320,1224,908,121},{320,1316,866,79},{320,1232,910,123},{320,1840,625,0},
        {0,1260,912,125},{688,1260,912,125},
        {320,1630,980,252},{320,1138,1034,306},{0,1538,1040,312},{560,1538,1040,312},
        {320,1600,1000,272},{320,1276,904,176},
        {0,1750,1056,387},{544,1750,1056,387},{320,1850,1000,331},
        {320,1766,1030,361},{320,1676,1042,373},{320,1601,1000,331}};
    unsigned phases=0;
    for(unsigned i=0;i<sizeof geometry/sizeof *geometry;i++) {
      unsigned limited=0;
      for(unsigned line=0;line<1646;line++) {
        unsigned y=geometry[i][0],width=geometry[i][1],h=geometry[i][2];
        phases++;
        reset(line);
        duration=(width*h>1600000 || h>1040) ? 3000 :
                 (width*h>1150000 || h>912) ? 2400 :
                 (width*h>960000 || h>832) ? 1800 : 1650;
        assert(!run(y,width,h) && writes==1 && !launch_pending && calls<=3);
        if(attempts121[0].action==LAUNCH_LIMIT) {
            assert(calls==1 && clock_us==100002 && !attempts121[0].delay);
            limited++;
            continue;
        }
        unsigned final=attempts121[launch_count-1].stamp.line;
        assert(attempts121[launch_count-1].action==LAUNCH_NOW);
        assert(clock_us<=110008);
        assert(!guard121.results[0].hits && !guard121.results[0].unknown &&
               !guard121.totals[1].overrun && guard121.results[0].write_us==duration);
        assert(guard121.results[0].wait_us==attempts121[launch_count-1].stamp.begin-100000);
        unsigned reserve=duration==3000 ? 300 : duration==2400 ? 241 : duration==1800 ? 182 : 167;
        for(unsigned n=0;n<reserve;n++) {
            unsigned pos=(final+n)%1646;
            assert((pos+1646+8-y)%1646>=h+16);
        }
      }
      assert(limited==geometry[i][3]);
    }
    unsigned y,w,h,line,expected,n=0,waited=0;
    while(scanf("%u %u %u %u %u",&y,&w,&h,&line,&expected)==5) {
        reset(line);
        assert(!run(y,w,h) && writes==1 && !launch_pending);
        if(expected>9999) {
            assert(calls==1 && attempts121[0].action==LAUNCH_LIMIT);
            n++;
            continue;
        }
        assert(attempts121[0].delay==expected);
        assert(attempts121[launch_count-1].action==LAUNCH_NOW);
        n++;waited+=calls>1;
    }
    assert(feof(stdin));
    printf("PASS %u phases, faults, replay=%u delayed=%u\n",phases,n,waited);
}
