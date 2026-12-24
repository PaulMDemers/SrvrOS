/* Same scheduler and user retry loop. Synthetic clock and scanline reads.
 * Runs as a host test and as a freestanding Q35 guest without physical MMIO. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <srvros/scheduler.h>
static uint64_t thread;
uint64_t scheduler_current_thread_id(void){return thread;}
static struct scheduler_stats counters;
void scheduler_snapshot(struct scheduler_stats *out){*out=counters;}
#ifdef HOME_SCAN_VM
static _Noreturn void finish(unsigned code,const char *s) {
    while(*s)__asm__ volatile("outb %0,$0xe9"::"a"(*s++));
    __asm__ volatile("outl %0,$0xf4"::"a"(code));
    for(;;)__asm__ volatile("cli; hlt");
}
#define assert(x) do { if(!(x))finish(17,"FAIL " #x "\n"); } while(0)
#else
#include <assert.h>
#include <stdio.h>
#endif
#include "../kernel/src/drivers/pro121_home_clock.h"
struct upload_stamp { uint64_t begin,end; uint32_t line,frame,after; };
static struct {struct { uint64_t cr3; } a; bool active,failed;} upload;
static bool valid,held,torn,clock_ok;
static unsigned line,writes,polls,calls,late;
static unsigned outbound,reentry,probe;
static long tick;
static uint64_t timer_monotonic_us(void){return tick;}
static uint64_t vmm_current_address_space(void){return 7;}
static bool upload_mode(void){return valid;}
static bool p121_ring_held(void){return held;}
bool pro121_home_clock(void){return clock_ok;}
bool bcm43602_exit_fenced(void){return true;}
static void pro121_upload_open(void){upload.active=true;}
static bool pro121_upload_close(void){upload.active=false;return true;}
#ifdef HOME_SCAN_VM
static void console_printf(const char *s,...){(void)s;}
#else
#include <stdarg.h>
#include <inttypes.h>
#include <string.h>
static bool output;
static void console_printf(const char *s,...) {
    if(!output)return;
    va_list ap;
    va_start(ap,s);
    for(;*s;s++) {
        if(*s!='%')putchar(*s);
        else if(*++s=='s')fputs(va_arg(ap,const char *),stdout);
        else {assert(*s=='u');printf("%" PRIu64,va_arg(ap,uint64_t));}
    }
    va_end(ap);
}
#endif
static bool upload_stamp(struct upload_stamp *s) {
    ++calls;
    unsigned pos=line+(unsigned)((tick-100000)*537/5440);
    *s=(struct upload_stamp){tick,tick+1+probe,pos%1646,pos/1646,pos/1646+torn};
    tick+=2+probe;
    return true;
}
#include "../kernel/src/drivers/pro121_home_scan.inc"
struct desk_rect {int x,y,w,h;};
static long srv_monotonic_us(void) {
    pro121_home_wait_event(3,false,tick);
    return tick;
}
static void srv_yield(void) {
    pro121_home_wait_event(3,true,0);
    pro121_home_wait_event(4,false,tick+123456); /* an unrelated task */
    if(late) {
        counters.sampled_ticks++;
        counters.switches+=2;
        counters.preemptions++;
    }
    tick+=5+late;
    polls++;
}
#include "../userspace/lib/include/srvros/gfx.h"
int blitrect(uint64_t x,uint64_t y,uint64_t w,uint64_t h,const uint32_t *p,uint64_t stride) {
    if(!p)return pro121_home_begin(3,x-0x44534c40);
    assert(stride==2560);
    if(home_scan.retries)tick+=reentry;
    int hint=pro121_home_try(3,x,y,w,h);
    if(hint)tick+=outbound;
    if(!hint){++writes;tick+=100;pro121_home_done(3);}
    return hint;
}
#include "../userspace/deskd/pro121_launch.h"
static void reset(unsigned start) {
    home_scan=(__typeof__(home_scan)){0};
    home_wait=(__typeof__(home_wait)){0};
    home_fallback=(__typeof__(home_fallback)){0};
    thread=11;
    counters=(struct scheduler_stats){0};
    outbound=reentry=probe=0;
    upload.a.cr3=7;
    upload.failed=upload.active=torn=false;
    valid=clock_ok=held=true;
    tick=100000;line=start;
    polls=calls=writes=late=0;
    assert(pro121_home_open());
}
static void check_charge(void) {
    const struct home_charge *c=&home_wait.peak;
    assert(c->charged==home_scan.peak && c->requested<=LAUNCH_US);
    assert(c->charged==c->probes+c->returning+c->loop+c->reentry+c->floor+c->unknown);
}
static void exercise_wait(void) {
    static const uint32_t pixel=0;
    struct desk_rect r={0,160,1400,1120};
    struct launch_wait wait={0};
    for(unsigned path=0;path<3;path++) {
        reset(650);
        /* With no injected delay the 6487 us hint takes 1298 five-us yields.
         * The three different interruptions must look identical in peak_us. */
        if(path==0)late=12503;
        if(path==1)outbound=12508;
        if(path==2)reentry=6018;
        assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
        assert(calls==2 && writes==1 && !home_scan.overruns && pro121_home_close());
        check_charge();
        const struct home_charge *c=&home_wait.peak;
        const struct home_retry *w=&c->worst;
        assert(home_wait.late==1 && c->charged==12511 && c->requested==6487 && !c->missing);
        assert(c->probes==2 && c->returning==1+outbound && c->reentry==reentry);
        assert(w->attempt==1 && w->region==1 && w->yields==polls);
        assert(w->hint_at==100001 && w->recheck==112510);
        assert(w->max_gap==(path==0?12508:path==1?0:5));
        assert(w->counters.switches==(path==0?2:0) && w->counters.preemptions==(path==0));
    }

    /* Two individually short waits can produce the very same peak. The
     * second has the greater excess even though its absolute wait is less. */
    reset(650);late=6495;
    struct desk_rect second={0,600,1200,800};
    assert(!launch_begin(&wait,2) && !launch_rect(&wait,r,&pixel,2560));
    assert(home_scan.spent==6503);
    late=6000;
    assert(!launch_rect(&wait,second,&pixel,2560));
    assert(home_scan.spent==12511 && polls==2 && calls==4 && writes==2);
    assert(!launch_begin(&wait,1));
    probe=11000;
    assert(!launch_rect(&wait,r,&pixel,2560));
    assert(pro121_home_close() && home_wait.late==2 && home_wait.peak.update==1);
    assert(home_wait.peak.worst.region==2 && home_wait.peak.worst.max_gap==6005);
    assert(home_wait.peak.loop==12505 && home_wait.peak.probes==4);
    check_charge();

    /* An exhausted update gets no further waits, even on an unsafe line.
     * Count updates, not regions, and retain the worst on the next begin. */
    reset(650);late=12503;
    assert(!launch_begin(&wait,2) && !launch_rect(&wait,r,&pixel,2560));
    torn=true;
    assert(!launch_rect(&wait,r,&pixel,2560));
    assert(polls==1 && calls==3 && writes==2 && home_scan.delays==1 && home_scan.limits);
    torn=false;late=0;
    assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
    assert(pro121_home_close() && home_wait.late==1 && home_wait.peak.update==1);
    assert(home_wait.peak.charged==12512 && home_wait.peak.probes==3);
    check_charge();

    /* Delayed probe with no hint. At the exact boundary no late update. */
    reset(650);probe=9999;
    assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
    assert(!polls && home_scan.peak==10000);
    probe=12510;
    assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
    assert(pro121_home_close() && home_wait.late==1 && home_wait.peak.update==2);
    assert(home_wait.peak.probes==12511 && !home_wait.peak.worst.request);
    check_charge();

    /* A broken clock sequence must remain unclassified. The kernel still
     * charges the complete hint for an early retry. */
    reset(650);
    assert(!pro121_home_begin(3,1));
    assert(pro121_home_try(3,0,160,1400,1120)==6487);
    pro121_home_wait_event(3,false,tick);
    pro121_home_wait_event(3,false,tick-1);
    line=1300;
    assert(!pro121_home_try(3,0,160,1400,1120));
    pro121_home_done(3);
    assert(pro121_home_close() && home_wait.peak.missing==1 && home_wait.peak.unknown==1);
    assert(home_wait.peak.floor==6484 && home_wait.peak.worst.fault==HOME_CLOCK_ORDER);
    check_charge();
}
/* Reproduce the 10,708 us peak with the actual kernel accounting. */
static void replay_thread(unsigned mode) {
    reset(339);
    assert(!pro121_home_begin(3,2));
    assert(pro121_home_try(3,0,160,1400,1120)==9644);
    if(mode!=1)pro121_home_wait_event(3,false,tick);
    thread=mode==2?17:11;
    if(mode==2 || mode==3)pro121_home_wait_event(3,false,tick);
    if(mode==2)pro121_home_wait_event(3,true,0);
    thread=11;
    if(mode!=1)pro121_home_wait_event(3,true,0);
    tick+=10704;
    counters.switches=4;
    if(mode!=1 && mode!=4)pro121_home_wait_event(3,false,tick);
    if(mode==5)thread=23;
    assert(!pro121_home_try(3,0,160,1400,1120));
    tick+=100;pro121_home_done(3);
    assert(!pro121_home_try(3,0,0,16,16));
    tick+=100;pro121_home_done(3);
    assert(pro121_home_close());
    check_charge();
    const struct home_charge *c=&home_wait.peak;
    const struct home_retry *r=&c->worst;
    assert(c->requested==9644 && c->charged==10708 && c->probes==3);
    assert(r->thread==11 && r->return_thread==thread && r->counters.switches==4);
    assert(r->hint_at==100001 && r->recheck==110706 && home_wait.closed==1);
    unsigned fault[]={0,HOME_NO_CLOCK,0,HOME_UNPAIRED_CLOCK,HOME_PENDING,HOME_OTHER_WRITER};
    assert(r->fault==fault[mode] && c->missing==!!r->fault);
    assert(r->siblings==(mode==2?2:0) && r->last_sibling==(mode==2?17:0));
    if(r->fault) {
        assert(c->unknown==10705 && home_wait.invalid==1 && !c->loop);
        assert(home_wait.failed[0].fault==r->fault && home_wait.failed[0].request==9644);
    } else assert(!c->unknown && c->loop==10704 && r->clocks==2 && r->markers==1);
}

static void exercise_trace(void) {
    for(unsigned i=0;i<6;i++)replay_thread(i);
    reset(600);torn=true;
    assert(!pro121_home_begin(3,1));
    for(unsigned i=0;i<8;i++) {
        assert(pro121_home_try(3,0,160,1400,1120)==20);
        tick+=30+i;
    }
    assert(!pro121_home_try(3,0,160,1400,1120) && pro121_home_close());
    assert(home_wait.invalid==8 && home_wait.closed==8);
    assert(home_wait.failed[0].attempt==1 && home_wait.failed[2].attempt==3);
    assert(home_wait.failed[3].attempt==8 && home_wait.peak.worst.attempt==8);
    assert(home_fallback.reason[HOME_TRIES].unstable==1);
    check_charge();

    reset(600);thread=0;
    assert(!pro121_home_begin(3,1) && pro121_home_try(3,0,160,1400,1120)>0);
    assert(!pro121_home_close() && home_wait.closed==1);
    assert(home_wait.failed[0].fault==(HOME_NO_THREAD|HOME_NO_CLOCK|HOME_NO_RECHECK));
    reset(600);
    assert(!pro121_home_begin(3,1) && pro121_home_try(3,0,160,1400,1120)>0);
    pro121_home_wait_event(3,true,0);
    pro121_home_wait_event(3,false,tick-2);
    valid=false;
    assert(!pro121_home_try(3,0,160,1400,1120) && !pro121_home_hints());
    assert(home_wait.failed[0].offending==100000);
    assert(home_wait.failed[0].fault==(HOME_UNPAIRED_YIELD|HOME_NO_CLOCK|HOME_CLOCK_ORDER|HOME_PENDING|HOME_NO_RECHECK));
    assert(pro121_home_close() && home_wait.closed==1);

    reset(0);
    assert(!pro121_home_begin(3,5));
    assert(!pro121_home_try(3,0,0,2560,1600));
    assert(!pro121_home_try(3,0,0,1200,1121));
    assert(!pro121_home_try(3,0,0,1652,1120));
    assert(!pro121_home_try(3,0,0,1700,1121));
    assert(!calls && home_scan.sizes==4 && home_fallback.updates==1);
    for(unsigned i=0;i<HOME_TRIES;i++) {
        assert(home_fallback.reason[i].multi==1 && home_fallback.reason[i].count==1);
        assert(home_fallback.reason[i].near==(i!=HOME_FULL));
    }
    assert(!pro121_home_try(3,0,0,1400,1120));
    assert(home_fallback.reason[HOME_LONG].count==1 && home_fallback.updates==1);
    assert(pro121_home_close());
    reset(339);probe=10000;
    assert(!pro121_home_begin(3,1) && !pro121_home_try(3,0,160,1400,1120));
    assert(home_fallback.reason[HOME_EMPTY].count==1 && pro121_home_close());
}
static void exercise(void) {
    exercise_trace();
    exercise_wait();
    _Static_assert(GFX_FLAG_PRO112_DESKTOP==0x80 && GFX_FLAG_SCANLINE_HINT==0x100,"graphics ABI");
    struct gfx_info info={.width=2560,.height=1600,.pitch=10240,.bpp=32};
    for(unsigned flags=0;flags<512;flags++) {
        info.flags=flags;
        assert(pro121_scanline_desktop(true,&info)==((flags&0x1f0)==0x100));
        assert(!pro121_scanline_desktop(false,&info));
    }
    info.flags=GFX_FLAG_SCANLINE_HINT;
    info.pitch++;
    assert(!pro121_scanline_desktop(true,&info));
    assert(home_clock_span(1974,19991,19994));
    assert(!home_clock_span(1900,19991,19994) && !home_clock_span(1974,0,0));
    reset(0);clock_ok=false;upload.active=false;
    assert(pro121_home_open() && !pro121_home_hints() && pro121_home_begin(3,1)<0);
    static const uint32_t pixel=0;
    struct desk_rect r={0,160,1400,1120};
    for(unsigned i=0;i<1646;i++) {
        reset(i);
        struct launch_wait wait={0};
        assert(!launch_begin(&wait,1) && pro121_home_begin(3,1)<0);
        assert(!launch_rect(&wait,r,&pixel,2560));
        assert(!wait.left && !home_scan.left && writes==1 && calls<=9 && home_scan.peak<=10000);
        assert(home_scan.tall+home_scan.limits==1 && pro121_home_close());
        check_charge();
        assert(!home_wait.late && !home_wait.peak.missing);
        assert(home_wait.closed==home_scan.delays && !home_wait.invalid);
        assert(home_fallback.updates==home_scan.limits);
        uint64_t total=home_fallback.admitted_pixels;
        for(unsigned j=0;j<HOME_REASONS;j++)total+=home_fallback.reason[j].pixels;
        assert(total==1400*1120);
    }
    reset(160);
    assert(pro121_home_begin(0,1)<0 && pro121_home_begin(3,17)<0 && pro121_home_begin(3,0)<0);
    assert(!pro121_home_begin(3,2));
    assert(!pro121_home_try(4,0,160,1200,600) && !calls && home_scan.left==2);
    int delay=pro121_home_try(3,0,160,1200,600);
    assert(delay>6000 && delay<6500);
    tick+=delay;
    assert(!pro121_home_try(3,0,160,1200,600));
    pro121_home_done(3);
    assert(!pro121_home_try(3,0,785,1200,600));
    assert(home_scan.limits==1 && home_scan.delays==1 && !home_scan.left);
    assert(home_fallback.reason[HOME_SHORT].count==1);
    reset(1200);
    assert(!pro121_home_begin(3,2));
    assert(!pro121_home_try(3,0,0,1652,1120) && !pro121_home_try(3,0,0,1200,1121));
    assert(!calls && home_scan.sizes==2);
    reset(160);torn=true;
    struct launch_wait wait={0};
    assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
    assert(calls==9 && writes==1 && home_scan.limits==1 && !home_scan.admitted);
    reset(650);late=12000;
    assert(!launch_begin(&wait,1) && !launch_rect(&wait,r,&pixel,2560));
    assert(calls==2 && writes==1 && polls==1 && home_scan.peak>10000);
    for(unsigned i=0;i<5;i++) {
        reset(600);assert(!pro121_home_begin(3,1));
        assert(pro121_home_try(3,0,160,1400,1120)>0);
        if(i==0)held=false;
        if(i==1)valid=false;
        if(i==2)upload.a.cr3++;
        if(i==3)tick-=2;
        assert(!pro121_home_try(3,i==4,160,1400,1120));
        assert(!pro121_home_hints() && !home_scan.left && pro121_home_begin(3,1)<0);
    }
    reset(1300);assert(!pro121_home_begin(3,1));
    assert(!pro121_home_try(3,0,0,1400,1120) && home_scan.copying);
    tick+=3000;pro121_home_done(3);
    assert(home_scan.overruns==1 && !pro121_home_hints() && pro121_home_close());
    reset(600);assert(!pro121_home_begin(3,1) && !pro121_home_close());
}
#define MESSAGE "PASS Pro Home 1646 phases, shared wait, retries, faults and cleanup\n"
#ifdef HOME_SCAN_VM
static uint32_t fw(unsigned selector,unsigned bytes) {
    __asm__ volatile("outw %w0,%w1"::"a"(selector),"d"(0x510));
    uint32_t value=0;
    for(unsigned i=0;i<bytes;i++) {
        uint8_t b;
        __asm__ volatile("inb %w1,%0":"=a"(b):"d"(0x511));
        value|=(uint32_t)b<<(8*i);
    }
    return value;
}

_Noreturn void home_scan_start(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cli; cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    if(!(c>>31))for(;;)__asm__ volatile("hlt");
    assert(fw(0,4)==0x554d4551 && fw(5,2)==1);
    uint64_t mode;
    __asm__ volatile("mov %%cr4,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr4"::"r"(mode|0x600):"memory");
    __asm__ volatile("mov %%cr0,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr0"::"r"((mode&~12ull)|65538):"memory");
    exercise();
    finish(16,MESSAGE);
}
#else
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--trace")) {
        output=true;
        for(unsigned i=0;i<6;i++) {
            replay_thread(i);
            puts("deskd: exited frames=1 fb_bytes=6273024");
        }
        reset(0);
        assert(!pro121_home_begin(3,5));
        assert(!pro121_home_try(3,0,0,2560,1600));
        assert(!pro121_home_try(3,0,0,1200,1121));
        assert(!pro121_home_try(3,0,0,1652,1120));
        assert(!pro121_home_try(3,0,0,1700,1121));
        assert(!pro121_home_try(3,0,0,1400,1120));
        assert(pro121_home_close());
        printf("deskd: exited frames=1 fb_bytes=%d\n",
            4*(2560*1600+1200*1121+1652*1120+1700*1121+1400*1120));
        return 0;
    }
    exercise();printf(MESSAGE);return 0;
}
#endif
