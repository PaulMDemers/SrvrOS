/* Bootstrap CPU only. Collect in static RAM before mounting the workspace.
 * Do not wake a peer to estimate the other physical core's residency. */
#include "pro121_cpu.h"
#include <srvros/console.h>
#include <srvros/power.h>
#include <srvros/scheduler.h>
#include <srvros/timer.h>

enum { POINTS=10 };
struct point {
    uint64_t tick,energy,limit;
    struct power_idle_raw idle;
    struct scheduler_idle_audit hlt;
};
static struct point points[POINTS];
static struct scheduler_wait_queue queue;

#ifdef PRO121_CPU_FIXTURE
#define SYNTHETIC 1
static bool supported(void) { return true; }
#else
#define SYNTHETIC 0
static uint64_t read_counter(unsigned index) {
    unsigned a,d;
    __asm__ volatile("lfence; rdmsr; lfence":"=a"(a),"=d"(d):"c"(index):"memory");
    return a|((uint64_t)d<<32);
}
static bool supported(void) {
    uint32_t a,b,c,d,vb,vd,vc,sig,fc,fd;
#define CPUID(n,A,B,C,D) __asm__ volatile("cpuid":"=a"(A),"=b"(B),"=c"(C),"=d"(D):"a"(n),"c"(0))
    CPUID(0,a,vb,vc,vd);
    if (a<6) return false;
    CPUID(1,sig,b,fc,fd);
    CPUID(6,a,b,c,d);
    if (sig!=0x306d4 || !power_cpu_supported(vb,vd,vc,sig,fc,fd,c)) return false;
    CPUID(0x80000000u,a,b,c,d);
    if (a<0x80000007u) return false;
    CPUID(0x80000007u,a,b,c,d);
#undef CPUID
    if (power_idle_supported(sig,d)!=POWER_IDLE_BROADWELL_MASK) return false;
    struct power_snapshot profile;
    return power_configure(&profile,read_counter(0x606),read_counter(0xce)) &&
           profile.nominal_mhz==2700 && profile.energy_shift==14;
}
#endif

static bool reached(void *target) { return timer_ticks()>=*(uint64_t *)target; }
static bool sleep_ticks(unsigned ticks) {
    uint64_t deadline=timer_ticks()+ticks;
    return scheduler_wait_timeout(&queue,reached,&deadline,deadline) &&
           reached(&deadline) && !queue.waiters;
}

static void sample(struct point *p) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    p->tick=timer_ticks();
    scheduler_idle_audit_snapshot(&p->hlt);
    p->idle.us=timer_monotonic_us();
#ifdef PRO121_CPU_FIXTURE
    /* Real scheduler, clock and HLT counts. No guest MSR access. */
    p->limit=0x408;
    p->energy=(uint32_t)(0xffff0000ull+p->idle.us*49152/1000000);
    p->idle.tsc_begin=p->idle.us*2700;
    p->idle.ticks[2]=p->idle.tsc_begin/2;
    p->idle.ticks[4]=p->idle.tsc_begin/4;
    p->idle.tsc_end=p->idle.tsc_begin+100;
#else
    static const unsigned msrs[]={0x3fc,0x3fd,0x3fe,0x60d,0x3f8,0x3f9,0x3fa};
    p->limit=read_counter(0xe2);
    p->energy=read_counter(0x611);
    p->idle.tsc_begin=read_counter(0x10);
    for (unsigned i=0;i<7;i++) p->idle.ticks[i]=read_counter(msrs[i]);
    p->idle.tsc_end=read_counter(0x10);
#endif
    if (flags&(1ull<<9)) __asm__ volatile("sti":::"memory");
}

void pro121_parked_measure(bool (*safe)(bool)) {
    unsigned count=0;
    struct power_idle_snapshot idle={.supported=POWER_IDLE_BROADWELL_MASK};
    struct scheduler_idle_audit end;
    bool armed=pro121_cpu_qualified() && safe(true) && supported() &&
               timer_idle_wakeup_ready() && sleep_ticks(200) && scheduler_idle_audit_start();
    if (armed) {
        for (unsigned i=0;i<POINTS;i++) {
            if (i && !sleep_ticks(400)) break;
            if (!timer_idle_wakeup_ready() || !pro121_cpu_qualified() || !safe(true)) break;
            struct point *p=&points[i];
            sample(p);
            power_idle_sample(&idle,p->idle);
            if (p->limit!=0x408 || p->energy>>32 || (i && idle.valid!=127)) break;
            count++;
        }
        scheduler_idle_audit_stop(&end);
    }
    for (unsigned i=0;i<count;i++) {
        const struct point *p=&points[i];
        const uint64_t *t=p->idle.ticks;
        console_printf("pro121-idle: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",
            (uint64_t)i,p->idle.us,p->tick,p->energy,p->limit,p->hlt.epoch,p->hlt.enters,p->hlt.returns,
            p->hlt.ready,p->idle.tsc_begin,p->idle.tsc_end,t[0],t[1],t[2],t[3],t[4],t[5],t[6]);
    }
    console_printf("pro121-residency: v=1 synthetic=%u samples=%u parked=%u shift=14 mask=127 writes=0\n",
        (uint64_t)SYNTHETIC,(uint64_t)count,(uint64_t)pro121_cpu_qualified());
}
