/* Single managed CPU, automatic diagnostic ELF only. No timer programming.
 * Collect in fixed RAM. Summarize after desktop return, never from IRQ0. */
#include "pro121_tick.h"

enum { TICK_CAP=2400, TICK_MIDDLE=750 };
struct tick_anchor { uint64_t before,pm_us,after; };
struct tick_pair { uint64_t entry,done; };
static struct {
    bool active,overflow,invalid,ready;
    unsigned count;
    uint64_t first,last;
    struct tick_anchor begin,middle,end;
    unsigned char saved_if[TICK_CAP]; /* 0 missing, 1 clear, 2 set */
    struct tick_pair samples[TICK_CAP];
} tick_audit;

static inline uint64_t tick_stamp(void) {
    uint32_t lo,hi;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
#include "pro121_jitter.inc"
#ifdef SRVROS_PRO121_AUTO
#include "pro121_usb_gap.inc"
#endif
static struct tick_anchor tick_anchor_read(void) {
    struct tick_anchor a;
    a.before=tick_stamp();
    a.pm_us=timer_monotonic_us();
    a.after=tick_stamp();
    return a;
}
void pro121_tick_open(void) {
    if(tick_audit.ready || !timer_idle_wakeup_ready())return;
    tick_audit.ready=true;
    tick_audit.begin=tick_anchor_read();
    __atomic_store_n(&tick_audit.active,true,__ATOMIC_RELEASE);
#ifdef SRVROS_PRO121_AUTO
    pro121_order_start();
#endif
}

static void tick_record(uint64_t entry,uint64_t done) {
    unsigned n=tick_audit.count;
    if(n>=TICK_CAP) {tick_audit.overflow=true;return;}
    uint64_t tick=timer_ticks();
    if(!n)tick_audit.first=tick;
    if(!entry || done<=entry || (n && (entry<=tick_audit.samples[n-1].done ||
        tick!=tick_audit.last+1)))tick_audit.invalid=true;
    tick_audit.samples[n]=(struct tick_pair){entry,done};
    tick_audit.last=tick;
    tick_audit.count=n+1;
    jitter_save(n);
    /* One additional reference sample, outside the measured service. */
    if(n+1==TICK_MIDDLE)tick_audit.middle=tick_anchor_read();
}

void pro121_tick_close(void) {
#ifdef SRVROS_PRO121_AUTO
    pro121_order_finish();
#endif
    __atomic_store_n(&tick_audit.active,false,__ATOMIC_SEQ_CST);
    if(tick_audit.ready)tick_audit.end=tick_anchor_read();
    unsigned count=tick_audit.count;
    bool ok=tick_audit.ready && timer_idle_wakeup_ready() && !tick_audit.invalid &&
        !tick_audit.overflow && count>TICK_MIDDLE;
    console_printf("pro121-tick: v=1 valid=%u count=%u first=%u last=%u overflow=%u\n",
        (uint64_t)ok,(uint64_t)count,tick_audit.first,tick_audit.last,(uint64_t)tick_audit.overflow);
    if(!ok)return;
    const struct tick_anchor *a[3]={&tick_audit.begin,&tick_audit.middle,&tick_audit.end};
    for(unsigned i=0;i<3;i++)
        console_printf("pro121-ref: %u %u %u %u\n",(uint64_t)i,a[i]->before,a[i]->pm_us,a[i]->after);
    /* Narrow groups around the dedicated worker. Each gap belongs to
     * the later entry, including the first entry of the next group. */
    for(unsigned i=0;i<count;) {
        unsigned end=i+(i<80?80:i<220?10:128);
        if(end>count)end=count;
        uint64_t low=UINT64_MAX,high=0,sum=0,shortest=UINT64_MAX,longest=0;
        unsigned peak=i;
        for(unsigned j=i;j<end;j++) {
            const struct tick_pair *p=&tick_audit.samples[j];
            uint64_t cost=p->done-p->entry;
            if(cost<low)low=cost;
            if(cost>high){high=cost;peak=j;}
            sum+=cost;
            if(j) {
                uint64_t gap=p->entry-tick_audit.samples[j-1].entry;
                if(gap<shortest)shortest=gap;
                if(gap>longest)longest=gap;
            }
        }
        console_printf("pro121-irq: %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,(uint64_t)(end-i),tick_audit.samples[i].entry,
            tick_audit.samples[end-1].entry,low,high,sum,(uint64_t)peak,shortest,longest);
        i=end;
    }
    jitter_report(count);
    pro121_startup_report();
#ifdef SRVROS_PRO121_AUTO
    usb_gap_report();
#endif
}
