/* Single boot CPU. Called with interrupts excluded, using the scheduler's
 * WB monitor line, periodic LAPIC wake source and existing ready check.
 * No firmware C-state, voltage, package limit or turbo policy writes. */
#include "pro112_cpu.h"
enum { PC_STEP_US=35000000, PC_RATIO=12, PC_STEPS=4 };
enum { PC_OK, PC_UNSUPPORTED, PC_CLOCK, PC_CONTROL, PC_WAKE, PC_RESTORE, PC_CANCEL };
struct pc_sample {
    uint64_t us,tsc,aperf,mperf,energy,c3,c6,c7,pc3,pc6,ctl;
};
static struct {
    bool armed,running,owned;
    unsigned step,fault,count;
    uint64_t original,target,final,misc,limit;
    uint64_t waits[PC_STEPS],longest[PC_STEPS];
    struct pc_sample point[PC_STEPS+1];
} pc112;

#ifndef PRO112_CPU_HOST
static void pc_leaf(unsigned leaf,unsigned *a,unsigned *b,unsigned *c,unsigned *d) {
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(0));
}
static uint64_t pc_read(unsigned reg) {
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(reg):"memory");
    return ((uint64_t)hi<<32)|lo;
}
static void pc_ratio_write(uint64_t value) {
    __asm__ volatile("wrmsr"::"c"(0x199),"a"((uint32_t)value),"d"((uint32_t)(value>>32)):"memory");
}
static void pc_monitor(void) {
    __asm__ volatile("monitor"::"a"(mwait_line),"c"(0),"d"(0):"memory");
}
static void pc_wait(unsigned hint) {
    __asm__ volatile("mwait"::"a"(hint),"c"(1):"memory");
}
static void pc_dispatch(void) {
    __asm__ volatile("sti; nop; cli":::"memory");
}
#endif

static bool pc_supported(void) {
    unsigned a,b,c,d;
    pc_leaf(0,&a,&b,&c,&d);
    if (a<6 || b!=0x756e6547 || d!=0x49656e69 || c!=0x6c65746e) return false;
    pc_leaf(1,&a,&b,&c,&d);
    if (a!=0x40661 || (c&(1u<<31)) || (c&0x88)!=0x88 || !(d&32)) return false;
    pc_leaf(5,&a,&b,&c,&d);
    if (a!=64 || b!=64 || (c&3)!=3 || !(d&0xf00) || !(d&0xf000)) return false;
    pc_leaf(6,&a,&b,&c,&d);
    if (!(a&4) || !(c&1)) return false; /* always-running APIC timer, APERF/MPERF */
    pc_leaf(0x80000000,&a,&b,&c,&d);
    if (a<0x80000007) return false;
    pc_leaf(0x80000007,&a,&b,&c,&d);
    if (!(d&256) || !timer_idle_wakeup_ready()) return false;
    uint64_t platform=pc_read(0xce);
    if (((platform>>8)&255)!=25 || ((platform>>40)&255)!=8 ||
        ((pc_read(0x606)>>8)&31)!=14 || !(pc_read(0x1b)&256)) return false;
    pc112.misc=pc_read(0x1a0);
    pc112.limit=pc_read(0xe2);
    pc112.original=pc112.final=pc_read(0x199);
    pc112.target=(pc112.original&~0xff00ull)|(PC_RATIO<<8);
    return (pc112.misc&0x50000)==0x50000 && ((pc112.original>>8)&255)>PC_RATIO;
}
void pro112_cpu_arm(void) {
    uint64_t flags=irq_save();
    if (!pc112.armed) {
        pc112.armed=true;
        if (!pc_supported()) pc112.fault=PC_UNSUPPORTED;
#ifndef PRO112_CPU_HOST
        else if (pro112_peers_begin && !pro112_peers_begin(true)) pc112.fault=PC_WAKE;
#endif
    }
    irq_restore(flags);
}
static void pc_snapshot(uint64_t us) {
    struct pc_sample *s=&pc112.point[pc112.count++];
    s->us=us;
    s->tsc=pc_read(0x10);
    s->aperf=pc_read(0xe8);
    s->mperf=pc_read(0xe7);
    s->energy=pc_read(0x611);
    s->c3=pc_read(0x3fc);
    s->c6=pc_read(0x3fd);
    s->c7=pc_read(0x3fe);
    s->pc3=pc_read(0x3f8);
    s->pc6=pc_read(0x3f9);
    s->ctl=pc_read(0x199);
}
static bool pc_scale_peers(bool lower) {
#ifdef PRO112_CPU_HOST
    return pc_test_peers(lower);
#else
    return !pro112_peers_scale || pro112_peers_scale(lower);
#endif
}
static void pc_stop(unsigned reason) {
    pc112.running=false;
    pc112.fault=reason;
    if (pc112.owned) {
        /* Only replace the ratio field we changed, even on readback drift. */
        uint64_t ctl=pc_read(0x199);
        pc_ratio_write((ctl&~0xff00ull)|(pc112.original&0xff00));
        if (!pc_scale_peers(false)) pc112.fault=PC_RESTORE;
        pc112.owned=false;
    }
    pc112.final=pc_read(0x199);
    if (pc112.final!=pc112.original) pc112.fault=PC_RESTORE;
}
void pro112_cpu_dim(bool dim) {
    uint64_t flags=irq_save();
    if (!dim && pc112.running) pc_stop(PC_CANCEL);
    if (dim && pc112.armed && !pc112.count && !pc112.fault) {
        if (!timer_idle_wakeup_ready() || pc_read(0x199)!=pc112.original) pc112.fault=PC_CONTROL;
        else {
            pc_snapshot(timer_monotonic_us());
            pc112.running=true;
        }
    }
    irq_restore(flags);
}
static bool pc_idle_step(void) {
    if (!pc112.running) return false;
    uint64_t now=timer_monotonic_us(),last=pc112.point[pc112.step].us;
    if (now<last || now-last>PC_STEP_US+1000000) { pc_stop(PC_CLOCK);return false; }
    if (now-last>=PC_STEP_US) {
        if (!timer_idle_wakeup_ready()) { pc_stop(PC_WAKE);return false; }
        pc_snapshot(now);
        if (pc112.point[pc112.step+1].ctl!=(pc112.owned?pc112.target:pc112.original)) {
            pc_stop(PC_CONTROL);return false;
        }
        if (++pc112.step==PC_STEPS) { pc_stop(PC_OK);return false; }
        if (pc112.step==1) {
            pc112.owned=true;
            if (!pc_scale_peers(true)) { pc_stop(PC_CONTROL);return false; }
            pc_ratio_write(pc112.target);
            if (pc_read(0x199)!=pc112.target) { pc_stop(PC_CONTROL);return false; }
        }
    }
    unsigned step=pc112.step;
    if (step<2) return false; /* Ordinary STI/HLT baseline and frequency-only phase. */
    pc_monitor();
    if (has_ready_thread_except(current_thread)) return true;
    uint64_t before=timer_monotonic_us();
    pc_wait(step==2 ? 0x10 : 0x20);
    uint64_t after=timer_monotonic_us();
    pc112.waits[step]++;
    if (after-before>pc112.longest[step]) pc112.longest[step]=after-before;
    if (after<before || after-before>SCHEDULER_MWAIT_LIMIT_US) pc_stop(PC_WAKE);
    /* Dispatch the pending interrupt before the next idle decision. */
    pc_dispatch();
    return true;
}
void pro112_cpu_report(void) {
    if (!pc112.armed) return;
    pro112_cpu_dim(false);
    for (unsigned i=0;i<pc112.count;i++) {
        const struct pc_sample *s=&pc112.point[i];
        console_printf("pro112-cpu-point: i=%u us=%u tsc=%u aperf=%u mperf=%u energy=%u c3=%u c6=%u c7=%u pc3=%u pc6=%u ctl=%u\n",
            (uint64_t)i,s->us,s->tsc,s->aperf,s->mperf,s->energy,s->c3,s->c6,s->c7,s->pc3,s->pc6,s->ctl);
    }
    console_printf("pro112-cpu: fault=%u count=%u original=%u target=%u final=%u misc=%u limit=%u c3=%u c6=%u max3=%u max6=%u\n",
        (uint64_t)pc112.fault,(uint64_t)pc112.count,pc112.original,pc112.target,pc112.final,
        pc112.misc,pc112.limit,pc112.waits[2],pc112.waits[3],pc112.longest[2],pc112.longest[3]);
}
