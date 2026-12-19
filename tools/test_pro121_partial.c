#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/deskd/pro121_partial.h"
#include "../userspace/deskd/scene.h"

static struct pro121_sample sample(unsigned line) {
    return (struct pro121_sample){.generation=1,.line=line,.sampled_us=100,.now_us=115,.coherent=true};
}

static void sweep(const char *name,struct desk_damage *d) {
    unsigned fits=0,retries=0;
    struct pro121_plan p={0};
    for(unsigned line=0;line<1646;line++) {
        p=pro121_plan_damage(d,2,1,sample(line),50,1000,false);
        /* Independent absolute timeline across adjacent frames. */
        bool expected=false;
        for(int origin=-1646;origin<=0;origin+=1646) {
            int first=origin+(int)p.bottom+2;
            int end=origin+1646+(int)p.top-8;
            if(first<=(int)line && ((int)line+1)*5440+((int)p.cost_us+15)*537<end*5440)
                expected=true;
        }
        assert((p.action==PRO121_FITS)==expected);
        fits+=p.action==PRO121_FITS;
        if(p.action==PRO121_RETRY) {
            retries++;
            /* Both endpoints of the 1 ms prediction fit even at max age. */
            for(unsigned step=100;step<=101;step++) {
                struct pro121_sample next=sample((line+step)%1646);
                next.now_us=150;
                assert(pro121_plan_damage(d,2,1,next,50,0,true).action==PRO121_FITS);
            }
            assert(pro121_plan_damage(d,2,1,sample(line),50,1001,false).action==PRO121_FALLBACK);
            assert(pro121_plan_damage(d,2,1,sample(line),50,1000,true).action==PRO121_FALLBACK);
            assert(pro121_plan_damage(d,2,1,sample(line),50,0,false).action==PRO121_FALLBACK);
        }
    }
    printf("%s rects=%u bytes=%llu band=%u..%u cost_us=%u fits=%u retry=%u\n",
        name,d->count,(unsigned long long)p.bytes,p.top,p.bottom,p.cost_us,fits,retries);
}

static void geometry(void) {
    struct desk_damage d;
    struct desktop_scene scene={.cursor_x=600,.cursor_y=400};
    desk_damage_init(&d,1280,800);
    desk_damage_add(&d,desktop_cursor_bounds(&scene));
    scene.cursor_x+=8;scene.cursor_y+=8;
    desk_damage_add(&d,desktop_cursor_bounds(&scene));
    assert(d.count==1);
    sweep("near_cursor",&d);
    d.count=0;
    scene.cursor_x=scene.cursor_y=0;
    desk_damage_add(&d,desktop_cursor_bounds(&scene));
    scene.cursor_x=1268;scene.cursor_y=782;
    desk_damage_add(&d,desktop_cursor_bounds(&scene));
    assert(d.count==2);
    sweep("long_cursor",&d);
    d.count=0;
    desk_damage_add(&d,(struct desk_rect){128,160,512,384});
    desk_damage_add(&d,(struct desk_rect){144,176,512,384});
    assert(d.count==1 && d.rects[0].w==528 && d.rects[0].h==400);
    sweep("window",&d);
    d.count=0;
    for(int i=0;i<=DESK_DAMAGE_MAX;i++)desk_damage_add(&d,(struct desk_rect){3*i,0,1,1});
    assert(d.count==1 && d.rects[0].w==1280);
    sweep("overflow_full",&d);
}

static void reject(void) {
    struct desk_damage d={.width=1280,.height=800,.count=1,.rects={{10,100,1,1}}};
    struct pro121_sample s=sample(1645);
    assert(pro121_plan_damage(&d,2,1,s,50,0,false).action==PRO121_FITS);
    assert(pro121_plan_damage(&d,1,1,s,50,0,false).action==PRO121_FALLBACK);
    assert(pro121_plan_damage(&d,2,2,s,50,0,false).action==PRO121_FALLBACK);
    assert(pro121_plan_damage(&d,2,1,s,0,0,false).action==PRO121_FALLBACK);
    s.coherent=false;
    assert(pro121_plan_damage(&d,2,1,s,50,0,false).action==PRO121_FALLBACK);
    s=sample(1646);
    assert(pro121_plan_damage(&d,2,1,s,50,0,false).action==PRO121_FALLBACK);
    s=sample(10);s.now_us=99;
    assert(pro121_plan_damage(&d,2,1,s,50,0,false).action==PRO121_FALLBACK);
    s.now_us=151;
    assert(pro121_plan_damage(&d,2,1,s,50,0,false).action==PRO121_FALLBACK);
    d.rects[0].w=INT32_MAX;
    assert(pro121_plan_damage(&d,2,1,sample(10),50,0,false).action==PRO121_FALLBACK);
    d.count=DESK_DAMAGE_MAX+1;
    assert(pro121_plan_damage(&d,2,1,sample(10),50,0,false).action==PRO121_FALLBACK);
}

static uint32_t front[1600][2560],back[1600][2560];
struct fixture {
    unsigned composed,observed,uploaded,expected,fail;
    struct pro121_opportunity o;
};
static void compose(void *ctx,struct desk_rect r) {
    struct fixture *f=ctx;
    assert(!f->observed && !f->uploaded);
    f->composed++;
    for(int y=r.y*2;y<(r.y+r.h)*2;y++)
        for(int x=r.x*2;x<(r.x+r.w)*2;x++)back[y][x]=(uint32_t)f->o.scan.generation;
}
static struct pro121_opportunity observe(void *ctx) {
    struct fixture *f=ctx;
    assert(f->composed==f->expected && !f->uploaded && !f->observed);
    f->observed++;
    return f->o;
}
static int upload(void *ctx,struct desk_rect r) {
    struct fixture *f=ctx;
    assert(f->observed==1);
    if(++f->uploaded==f->fail)return -1;
    for(int y=r.y*2;y<(r.y+r.h)*2;y++)
        memcpy(&front[y][2*r.x],&back[y][2*r.x],r.w*8u);
    return 0;
}
static void present(void) {
    struct pro121_pending p={0};
    struct pro121_plan plan;
    const struct desktop_present_ops ops={compose,upload};
    desk_damage_init(&p.damage,1280,800);
    desk_damage_add(&p.damage,(struct desk_rect){100,100,8,8});
    struct fixture f={.expected=1,.o={sample(200),1000}};
    assert(!pro121_present_batch(&p,1,&ops,&f,observe,50,&plan));
    assert(plan.action==PRO121_RETRY && p.retried && !f.uploaded && !front[200][200]);
    desk_damage_add(&p.damage,(struct desk_rect){400,109,8,8});
    f=(struct fixture){.expected=2,.o={sample(299),1000}};
    f.o.scan.generation=2;
    assert(!pro121_present_batch(&p,2,&ops,&f,observe,50,&plan));
    assert(plan.action==PRO121_FITS && f.uploaded==2 && !p.damage.count && !p.retried);
    assert(front[200][200]==2 && front[233][815]==2 && !front[200][216] && !front[234][815]);
    desk_damage_add(&p.damage,(struct desk_rect){0,0,2,2});
    desk_damage_add(&p.damage,(struct desk_rect){1278,798,2,2});
    f=(struct fixture){.expected=2,.o={sample(500),0},.fail=1};
    assert(pro121_present_batch(&p,1,&ops,&f,observe,50,&plan)==-1);
    assert(plan.action==PRO121_FALLBACK && f.uploaded==2 && p.damage.count==2);
    f=(struct fixture){.expected=2,.o={sample(500),0}};
    assert(!pro121_present_batch(&p,1,&ops,&f,observe,50,&plan));
    assert(!p.damage.count && front[0][0]==1 && front[1599][2559]==1);
    assert(!pro121_present_batch(&p,1,&ops,&f,observe,50,&plan) && plan.action==PRO121_EMPTY);
}
/* Run the exact diagnostic adapter with a synthetic clock and panel. */
struct present_frame {unsigned composed,uploaded;};
static long tick,step;
static int beam;
static long srv_monotonic_us(void) {return tick+=step;}
static int blitrect(uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *buf,uint64_t stride) {
    assert(x==0x44534c31 && !y && !w && !h && !buf && !stride);
    return beam;
}
static void compose_frame_rect(void *ctx,struct desk_rect r) {
    assert(r.w>0);
    ((struct present_frame *)ctx)->composed++;
}
static int upload_frame_rect(void *ctx,struct desk_rect r) {
    assert(r.h>0);
    ((struct present_frame *)ctx)->uploaded++;
    return 0;
}
static void desk_log(const char *format,...) {assert(strstr(format,"pro121-scan:") || strstr(format,"pro121-motion"));}
#include "../userspace/deskd/pro121_scan_present.h"

#include "../userspace/deskd/pro121_motion.h"

static void interactive(void) {
    assert(!motion_phase(3999999));
    for(unsigned i=0;i<=5;i++)assert(strlen(motion_prompt(i))<96);
    for(unsigned i=1;i<=5;i++) {
        unsigned start=4000000+(i-1)*10000000;
        assert(motion_phase(start-1)==i-1 && motion_phase(start)==i);
    }
    struct scan_trial t={.begin=1000};
    struct motion_trial m={.phase=2};
    t.pending.retried=true;
    motion_record(&m,1,&t,0,0,0,0);
    assert(m.deferred_at==1000);
    t.pending.retried=false;
    t.begin=11000;
    motion_record(&m,2,&t,0,0,0,11321);
    const struct motion_row *r=&m.rows[2][1];
    assert(!m.bad && !m.deferred_at && r->count==1 && r->retries==1 && r->recovered==1);
    assert(r->merged==1 && r->gap_sum==10000 && r->complete_max==10321);
    assert(!m.rows[2][2].count);
    m.phase=4;
    t.pending.retried=true;
    motion_record(&m,2,&t,0,0,0,0);
    t.pending.retried=false;
    t.begin=23200;
    t.fallback=1;
    motion_record(&m,0,&t,0,0,0,26000);
    r=&m.rows[4][2];
    assert(!m.bad && r->missed==1 && !r->merged && r->gap_max==12200 && r->complete_sum==15000);
    motion_report(&m);
    t.pending.retried=true;
    motion_record(&m,1,&t,1,0,0,0);
    t.pending.retried=false;
    t.begin--;
    motion_record(&m,1,&t,1,0,0,25000);
    assert(m.bad);
}

static void diagnostic(void) {
    struct desk_damage d;
    desk_damage_init(&d,1280,800);
    desk_damage_add(&d,(struct desk_rect){320,160,640,160});
    unsigned deferred=0;
    for(beam=0;beam<1646;beam++) {
        struct scan_trial t={0};
        struct present_frame f={0};
        uint64_t bytes=0;
        step=5;
        assert(!scan_present(&t,&f,&d,&bytes));
        assert(f.composed==1 && !t.frame);
        if(t.deferred) {
            deferred++;
            assert(!f.uploaded && !bytes && t.pending.retried);
            /* The ordinary pass arrives at the same unsafe phase. */
            assert(!scan_present(&t,&f,&d,&bytes));
            assert(t.deferred==1 && t.fallback==1 && t.missed==1 && f.composed==2);
        } else assert(t.fits==1);
        assert(f.uploaded==1 && bytes==640*160*16 && !t.pending.retried);
    }
    /* 320 rows, two trailing, nine leading, 101 elapsed during the budget. */
    assert(deferred==432);
    struct scan_trial t={0};
    struct present_frame f={0};
    uint64_t bytes=0;
    beam=400;
    assert(!scan_present(&t,&f,&d,&bytes) && t.deferred==1);
    desk_damage_add(&d,(struct desk_rect){1,180,4,4});
    beam=1387;
    assert(!scan_present(&t,&f,&d,&bytes) && t.fits==1 && t.recovered==1 && f.uploaded==2);
    assert(bytes==(640*160+16)*16);
    beam=-1;
    assert(!scan_present(&t,&f,&d,&bytes) && t.invalid==1 && t.fallback==1);
    beam=400;step=51;
    assert(!scan_present(&t,&f,&d,&bytes) && t.invalid==2 && t.fallback==2);
    assert(f.uploaded==6 && bytes==3*(640*160+16)*16);
    scan_report_trial(&t);
}

int main(void) {
    interactive();
    diagnostic();
    printf("profile %u %u %u\n",PRO121_SMALL_US,PRO121_WINDOW_US,PRO121_DISPATCH_US);
    geometry();reject();present();
    puts("RAM presentation passed");
}
