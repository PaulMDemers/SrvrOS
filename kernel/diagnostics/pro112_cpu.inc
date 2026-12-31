/* Boot CPU battery idle policy. Called with interrupts excluded, using the scheduler's
 * WB monitor line, periodic LAPIC wake source and existing ready check.
 * No firmware C-state, voltage, package limit or turbo policy writes. */
#include "pro112_cpu.h"
enum { PC_RATIO=12, PC_POINTS=4, PC_WORK_CYCLES=4, PC_C7S=0x32 };
enum { PC_OK, PC_UNSUPPORTED, PC_CLOCK, PC_CONTROL, PC_WAKE, PC_RESTORE };
struct pc_sample {
    uint64_t us,tsc,aperf,mperf,energy,c3,c6,c7,pc2,pc3,pc6,pc7,ctl;
};
static struct {
    bool armed,running;
    unsigned fault,count;
    uint64_t cycles,restores,original,target,final,waits,longest;
    struct pc_sample point[2*PC_WORK_CYCLES];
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

#include "pro112_package.inc"

/* Count reference cycles between real switches during an opted-in idle
 * interval. IRQ time stays with the interrupted context. Use lifetime IDs,
 * never keep thread pointers, and do no allocation or I/O on a switch. */
enum { PC_WORK_ROWS=32 };
struct pc_work_row {
    uint64_t id,pid,turns,ref,peak;
    char name[24];
};
struct pc_work_interval {
    struct pc_work_row rows[PC_WORK_ROWS];
    uint64_t count,last,invalid;
};
static struct pc_work_interval pc_work[PC_WORK_CYCLES];
static struct pc_work_interval *pc_recording;
static bool pc_work_enabled;

static void pc_work_charge(uint64_t ref) {
    struct pc_work_interval *w=pc_recording;
    const struct thread *t=thread_at(current_thread);
    uint64_t pid=process_pid(t->user_context);
    if (!t->identity || ref<w->last) { w->invalid++;return; }
    unsigned i=0;
    while (i<w->count && (w->rows[i].id!=t->identity || w->rows[i].pid!=pid)) i++;
    if (i==PC_WORK_ROWS) { w->invalid++;return; }
    struct pc_work_row *r=&w->rows[i];
    if (i==w->count) {
        w->count++;
        r->id=t->identity;
        r->pid=pid;
        const char *name=t->name?t->name:"unknown";
        for (unsigned j=0;j+1<sizeof r->name && name[j];j++) {
            unsigned char c=name[j];
            r->name[j]=c>32 && c<127 && c!='='?(char)c:'_';
        }
    }
    uint64_t elapsed=ref-w->last;
    w->last=ref;
    r->turns++;
    r->ref+=elapsed;
    if (elapsed>r->peak) r->peak=elapsed;
}
static void pc_work_switch(void) {
    if (pc_recording) pc_work_charge(pc_read(0xe7));
}
static void pc_work_report(void) {
    if (!pc_work_enabled) return;
    for (uint64_t i=0;i<pc112.cycles && i<PC_WORK_CYCLES;i++) {
        const struct pc_work_interval *w=&pc_work[i];
        console_printf("pro112-work: cycle=%u count=%u invalid=%u\n",i,w->count,w->invalid);
        for (uint64_t j=0;j<w->count;j++) {
            const struct pc_work_row *r=&w->rows[j];
            console_printf("pro112-turn: cycle=%u id=%u pid=%u name=%s turns=%u ref=%u peak=%u\n",
                i,r->id,r->pid,r->name,r->turns,r->ref,r->peak);
        }
    }
}

static bool pc_supported(void) {
    unsigned a,b,c,d;
    pc_leaf(0,&a,&b,&c,&d);
    if (a<6 || b!=0x756e6547 || d!=0x49656e69 || c!=0x6c65746e) return false;
    pc_leaf(1,&a,&b,&c,&d);
    if (a!=0x40661 || (c&(1u<<31)) || (c&0x88)!=0x88 || !(d&32)) return false;
    pc_leaf(5,&a,&b,&c,&d);
    /* Match the peer gate, including all four C7 substates on this CPU. */
    if (a!=64 || b!=64 || c!=3 || d!=0x42120) return false;
    pc_leaf(6,&a,&b,&c,&d);
    if (!(a&4) || !(c&1)) return false; /* always-running APIC timer, APERF/MPERF */
    pc_leaf(0x80000000,&a,&b,&c,&d);
    if (a<0x80000007) return false;
    pc_leaf(0x80000007,&a,&b,&c,&d);
    if (!(d&256) || !timer_idle_wakeup_ready()) return false;
    uint64_t platform=pc_read(0xce);
    if (((platform>>8)&255)!=25 || ((platform>>40)&255)!=8 ||
        ((pc_read(0x606)>>8)&31)!=14 || !(pc_read(0x1b)&256)) return false;
    uint64_t misc=pc_read(0x1a0);
    pc112.original=pc112.final=pc_read(0x199);
    pc112.target=(pc112.original&~0xff00ull)|(PC_RATIO<<8);
    return (misc&0x50000)==0x50000 && ((pc112.original>>8)&255)==37;
}
void pro112_cpu_arm(void) {
    uint64_t flags=irq_save();
    if (!pc112.armed) {
        pc112.armed=true;
        if (!pc_supported()) pc112.fault=PC_UNSUPPORTED;
        else if (!pro112_peers_begin(true)) pc112.fault=PC_WAKE;
        else {
            pc_package_capture(0);
            const struct initramfs_file *work=initramfs_find("/Home-idle-work");
            pc_work_enabled=work && work->size==1 && work->data[0]=='1';
        }
    }
    irq_restore(flags);
}
/* Bound the diagnostics, never the number or duration of idle cycles. */
static void pc_snapshot(uint64_t ctl) {
    if (pc112.count>=(pc_work_enabled?2*PC_WORK_CYCLES:PC_POINTS)) return;
    struct pc_sample *s=&pc112.point[pc112.count++];
    s->us=timer_monotonic_us();
    s->tsc=pc_read(0x10);
    s->aperf=pc_read(0xe8);
    s->mperf=pc_read(0xe7);
    s->energy=pc_read(0x611);
    s->c3=pc_read(0x3fc);
    s->c6=pc_read(0x3fd);
    s->c7=pc_read(0x3fe);
    s->pc2=pc_read(0x60d);
    s->pc3=pc_read(0x3f8);
    s->pc6=pc_read(0x3f9);
    s->pc7=pc_read(0x3fa);
    s->ctl=ctl;
    if (pc_work_enabled) {
        if (pc_recording) {
            pc_work_charge(s->mperf);
            pc_recording=NULL;
        } else {
            pc_recording=&pc_work[(pc112.count-1)/2];
            pc_recording->last=s->mperf;
        }
    }
}
static void pc_stop(unsigned reason) {
    pc112.running=false;
    uint64_t ctl=pc_read(0x199);
    if (reason==PC_OK) {
        pc_snapshot(ctl);
        if (ctl!=pc112.target) reason=PC_CONTROL;
    }
    pc_recording=NULL;
    pc112.fault=reason;
    /* A partial peer transition must also restore every participant. */
    pc_ratio_write((ctl&~0xff00ull)|(pc112.original&0xff00));
    bool restored=pro112_peers_scale(false);
    pc112.final=pc_read(0x199);
    if (!restored || pc112.final!=pc112.original) pc112.fault=PC_RESTORE;
    else pc112.restores++;
}
void pro112_cpu_dim(bool dim) {
    uint64_t flags=irq_save();
    if (!dim && pc112.running) pc_stop(PC_OK);
    if (dim && pc112.armed && !pc112.running && !pc112.fault) {
        if (!pc112.cycles) pc_package_capture(1);
        if (!timer_idle_wakeup_ready() || pc_read(0x199)!=pc112.original) pc112.fault=PC_CONTROL;
        else if (!pro112_peers_scale(true)) pc_stop(PC_CONTROL);
        else {
            pc_ratio_write(pc112.target);
            uint64_t ctl=pc_read(0x199);
            if (ctl!=pc112.target) pc_stop(PC_CONTROL);
            else {
                pc_snapshot(ctl);
                pc112.cycles++;
                pc112.running=true;
            }
        }
    }
    irq_restore(flags);
}
bool pro112_cpu_idle_active(void) {
    uint64_t flags=irq_save();
    bool active=pc112.running;
    irq_restore(flags);
    return active;
}
static bool pc_idle_step(void) {
    if (!pc112.running) return false;
    if (!timer_idle_wakeup_ready()) { pc_stop(PC_WAKE);return false; }
    pc_monitor();
    if (has_ready_thread_except(current_thread)) return true;
    uint64_t before=timer_monotonic_us();
    pc_wait(PC_C7S);
    uint64_t after=timer_monotonic_us();
    pc112.waits++;
    if (after<before) pc_stop(PC_CLOCK);
    else {
        if (after-before>pc112.longest) pc112.longest=after-before;
        if (after-before>SCHEDULER_MWAIT_LIMIT_US) pc_stop(PC_WAKE);
    }
    pc_dispatch();
    return true;
}
void pro112_cpu_report(void) {
    if (!pc112.armed) return;
    pro112_cpu_dim(false);
    pc_package_report();
    pc_work_report();
    for (unsigned i=0;i<pc112.count;i++) {
        const struct pc_sample *s=&pc112.point[i];
        console_printf("pro112-cpu-point: i=%u us=%u tsc=%u aperf=%u mperf=%u energy=%u c3=%u c6=%u c7=%u pc2=%u pc3=%u pc6=%u pc7=%u ctl=%u\n",
            (uint64_t)i,s->us,s->tsc,s->aperf,s->mperf,s->energy,
            s->c3,s->c6,s->c7,s->pc2,s->pc3,s->pc6,s->pc7,s->ctl);
    }
    console_printf("pro112-cpu-home: fault=%u cycles=%u restores=%u original=%u target=%u final=%u waits=%u max_us=%u\n",
        (uint64_t)pc112.fault,pc112.cycles,pc112.restores,pc112.original,pc112.target,pc112.final,
        pc112.waits,pc112.longest);
}
