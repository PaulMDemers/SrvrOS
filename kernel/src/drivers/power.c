#include <srvros/power.h>
#include <srvros/console.h>
#include <srvros/timer.h>
#include <srvros/scheduler.h>
#ifdef SRVROS_AP_PROBE
#include <srvros/package_audit.h>
#endif

static struct power_snapshot snapshot;
static struct power_sampler sampler;
static bool initialized;
static uint64_t next_tick;
#define POWER_CAPTURE_CAPACITY 24
static struct power_snapshot capture[POWER_CAPTURE_CAPACITY];
#ifdef SRVROS_AIR71_CPU_WAKE
#include "../air71_cpu_wake.h"
struct wake_counts air71_wakes;
bool air71_counting;
static struct wake_counts wake_samples[POWER_CAPTURE_CAPACITY];
static void wake_report(unsigned index) {
    const uint64_t *v=wake_samples[index].lines;
    const struct tick_counts *t=&wake_samples[index].ticks;
    const struct usb_counts *u=&wake_samples[index].usb;
    const struct hub_counts *h=&wake_samples[index].hub;
    const struct wait_counts *w=&wake_samples[index].waits;
    const struct forecast_counts *f=&wake_samples[index].forecast;
    const struct preidle_counts *p=&wake_samples[index].preidle;
    const struct timer_plan *plan=&p->plan;
    console_printf("cpu-plan: v=1 i=%u counts=%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,plan->accepted,plan->fallback,plan->checked,plan->unsafe,plan->min_margin,plan->max_margin);
    console_printf("cpu-preidle: v=1 i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,p->issued,p->clear,p->reentered,p->matched,p->interrupted,p->switched,
        p->busy,p->changed,p->wrong_tick,p->timed,p->span_error,p->max_error,p->remaining_sum,
        p->shortest,p->longest,p->under_20ms,p->under_19ms);
    console_printf("cpu-forecast: v=1 i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,f->gap[0],f->gap[1],f->gap[2],f->gap[3],f->gap[4],f->farther,f->absent,
        f->max_gap,f->issued,f->matched,f->interrupted,f->busy,f->changed,f->late,f->timed,
        f->error_sum,f->max_early,f->max_late,f->over_ms);
    console_printf("cpu-waits: v=1 i=%u counts=%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,w->short_blocks,w->short_due,w->extended,w->on_time,w->late,w->early);
    console_printf("cpu-hub: v=1 i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u ports=%u,%u,%u,%u\n",
        (uint64_t)index,h->requests,h->slowed,h->deferred,h->replies,h->changed,h->connection,
        h->flagged,h->errors,h->timeouts,h->seen,h->status[0],h->status[1],h->status[2]);
    console_printf("cpu-usb: v=1 i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,u->due,u->alone,u->with_sleep,u->passes,u->quiet,u->events,u->transfers,
        u->hid,u->pad,u->storage,u->hub,u->submits,u->hub_requests,u->repeat_armed,u->repeat_due,u->guarded);
    console_printf("cpu-tick: v=1 i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,t->clear,t->sleep_only,t->other_due,t->veto,t->ready,t->net,t->io,
        t->clear_long,t->sleep_long);
    console_printf("cpu-wake: i=%u lines=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)index,v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],v[11],v[12],v[13],v[14],v[15],v[16]);
}
#endif
static unsigned capture_count;
static bool capturing,capture_overflow;
static uint64_t capture_last;
static struct scheduler_wait_queue wake;
static uint32_t idle_monitor, idle_leaf1_b, idle_leaf5[4];
static uint64_t idle_config_start;
static bool idle_auditing, mwait_capture, mwait_passed;
static bool idle_arat, deep_capture;
static bool idle_mwait_profile;
/* Capture-only CPU0 prerequisites. CPUID describes addressable topology,
 * never live AP state. Three fixed leaf-B subleaves include the Haswell
 * terminator; unknown layouts remain raw/unavailable to the collector. */
static uint32_t idle_max_leaf, idle_topology[3][4];
static uint64_t idle_apic_start, idle_misc_start;
#ifdef SRVROS_POWER_HOST_TEST
static uint64_t lock(void) { return 0; }
static void unlock(uint64_t flags) { (void)flags; }
void power_test_cpuid(unsigned,unsigned,uint32_t *,uint32_t *,uint32_t *,uint32_t *);
uint64_t power_test_read_msr(unsigned);
#define cpuid_count power_test_cpuid
#define read_msr power_test_read_msr
#else
static uint64_t lock(void) { uint64_t f;__asm__ volatile("pushfq;popq %0;cli":"=r"(f)::"memory");return f; }
static void unlock(uint64_t f) { if(f&(1ull<<9)) __asm__ volatile("sti":::"memory"); }
static void cpuid_count(unsigned leaf,unsigned subleaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(subleaf));
}
static uint64_t read_msr(unsigned n) {
    uint32_t a,d;__asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(n));return a|((uint64_t)d<<32);
}
#endif
static void cpuid(unsigned leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    cpuid_count(leaf,0,a,b,c,d);
}
#ifdef SRVROS_AIR71_CPU_WAKE
#include "air71_mwait.inc"
#endif
static void sample(void) {
    /* A handful of CPU-local reads; no sleeping/I/O while IRQs are masked. */
    uint64_t f=lock();
    struct power_raw raw={.energy=read_msr(0x611),.aperf=read_msr(0xe8),.mperf=read_msr(0xe7)};
    raw.us=timer_monotonic_us();power_sample(&sampler,&snapshot,raw);
    if(snapshot.idle.supported) {
        static const unsigned registers[POWER_IDLE_COUNT]={0x3fc,0x3fd,0x3fe,0x60d,0x3f8,0x3f9,0x3fa,0x630,0x631,0x632};
        struct power_idle_raw idle={.us=raw.us,.tsc_begin=read_msr(0x10)};
        for(unsigned i=0;i<POWER_IDLE_COUNT;i++)
            if(snapshot.idle.supported&(1u<<i)) idle.ticks[i]=read_msr(registers[i]);
        idle.tsc_end=read_msr(0x10);power_idle_sample(&snapshot.idle,idle);
    }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (capturing && mwait_capture) air71_idle_sample(raw.us-air71_wakes.hub.start_us);
    else if (capturing && air71_counting) {
        uint64_t wakes=0;
        for (unsigned i=0;i<17;i++) wakes+=air71_wakes.lines[i];
        air71_repeat_sample(raw.us,raw.us-air71_wakes.hub.start_us,(uint32_t)raw.energy,
            wakes,air71_wakes.lines[0]);
    }
#endif
    if(capturing && (raw.us<capture_last || raw.us-capture_last>=5000000)) {
        if(idle_auditing) scheduler_idle_audit_snapshot(&snapshot.idle_entry);
        if(capture_count<POWER_CAPTURE_CAPACITY) {
#ifdef SRVROS_AIR71_CPU_WAKE
            wake_samples[capture_count]=air71_wakes;
#endif
            capture[capture_count++]=snapshot;
#ifdef SRVROS_AIR71_PLATFORM
            extern void air71_platform_sample(uint64_t);
            air71_platform_sample(raw.us);
#elif defined(SRVROS_AP_PROBE)
            /* Reuse this retained checkpoint, with no new polling/worker.
             * The isolated platform backend is inert unless natively bound. */
            platform_audit_sample(raw.us);
#endif
        }
        else capture_overflow=true;
        capture_last=raw.us;
    }
    next_tick=timer_ticks()+100;unlock(f);
}
static bool due(void *arg) { (void)arg;return timer_ticks()>=next_tick; }
static void worker(void *arg) {
    (void)arg;
    for(;;) { scheduler_wait_timeout(&wake,due,0,next_tick);if(due(0)) sample(); }
}
void power_init(void) {
    if(initialized) return;
    initialized=true;snapshot.state=POWER_UNAVAILABLE;
    uint32_t max,b,c,d,vb,vc,vd,sig,fc,fd,a;
    cpuid(0,&max,&vb,&vc,&vd);
    if(max<6 || !timer_reference_ready()) goto done;
    cpuid(1,&sig,&b,&fc,&fd);idle_leaf1_b=b;cpuid(6,&a,&b,&c,&d);idle_arat=(a&4)!=0;
    if(!power_cpu_supported(vb,vd,vc,sig,fc,fd,c)) goto done;
    uint64_t units=read_msr(0x606),platform=read_msr(0xce);
    if(!power_configure(&snapshot,units,platform)) goto done;
    uint32_t ext,ed;
    cpuid(0x80000000,&ext,&b,&c,&d);
    if(ext>=0x80000007) {
        cpuid(0x80000007,&a,&b,&c,&ed);
        snapshot.idle.supported=power_idle_supported(sig,ed);
        if(snapshot.idle.supported) {
#if defined(SRVROS_AIR71_CPU_WAKE) || defined(SRVROS_AIR71_C3)
            idle_mwait_profile=sig==0x306d4 && snapshot.idle.supported==POWER_IDLE_BROADWELL_MASK;
#else
            idle_mwait_profile=snapshot.idle.supported==POWER_IDLE_MASK;
#endif
            idle_max_leaf=max;
            idle_monitor=(fc>>3)&1;
            if(idle_monitor) cpuid(5,&idle_leaf5[0],&idle_leaf5[1],&idle_leaf5[2],&idle_leaf5[3]);
        }
    }
    sample();
    if(scheduler_spawn_io_service("power",worker,0,due)) snapshot.state=POWER_ACTIVE;
done:
    power_print_status();
}
void power_status(struct power_snapshot *out) {
    if(!out) return;
    uint64_t f=lock();*out=snapshot;power_expire(out,timer_monotonic_us());unlock(f);
}
static void print_idle(const char *prefix,const struct power_idle_snapshot *s) {
    console_printf("%s: supported=%u valid=%u rejected=%u sample_us=%u interval_us=%u interval_tsc=%u tsc_begin=%u tsc_end=%u c0_raw=%u c0_bp=%u c1_raw=%u c1_bp=%u c2_raw=%u c2_bp=%u c3_raw=%u c3_bp=%u c4_raw=%u c4_bp=%u c5_raw=%u c5_bp=%u c6_raw=%u c6_bp=%u c7_raw=%u c7_bp=%u c8_raw=%u c8_bp=%u c9_raw=%u c9_bp=%u\n",
        prefix,(uint64_t)s->supported,(uint64_t)s->valid,s->rejected,s->raw.us,s->interval_us,s->interval_tsc,s->raw.tsc_begin,s->raw.tsc_end,
        s->raw.ticks[0],s->basis_points[0],
        s->raw.ticks[1],s->basis_points[1],
        s->raw.ticks[2],s->basis_points[2],
        s->raw.ticks[3],s->basis_points[3],
        s->raw.ticks[4],s->basis_points[4],
        s->raw.ticks[5],s->basis_points[5],
        s->raw.ticks[6],s->basis_points[6],
        s->raw.ticks[7],s->basis_points[7],
        s->raw.ticks[8],s->basis_points[8],
        s->raw.ticks[9],s->basis_points[9]);
}
void power_print_status(void) {
    struct power_snapshot s;power_status(&s);
    console_printf("power: state=%u flags=%u sample_us=%u interval_us=%u samples=%u rejected=%u package_uj=%u package_mw=%u active_mhz=%u nominal_mhz=%u\n",
        (uint64_t)s.state,(uint64_t)s.flags,s.sampled_us,s.interval_us,s.samples,s.rejected,s.package_uj,s.package_mw,s.active_mhz,(uint64_t)s.nominal_mhz);
    console_printf("power: units=%x platform=%x energy=%x aperf=%x mperf=%x; read-only package energy / CPU0 active frequency; native acceptance pending\n",
        s.raw_units,s.raw_platform,s.raw.energy,s.raw.aperf,s.raw.mperf);
    if(s.idle.supported) print_idle("power-idle",&s.idle);
}

static bool capture_start(bool mwait,bool deep) {
    uint64_t f=lock();
    if(capturing || snapshot.state!=POWER_ACTIVE || (mwait && (!snapshot.idle.supported || !idle_mwait_profile))) { unlock(f);return false; }
    mwait_passed=false;
    if(snapshot.idle.supported) {
        if(!scheduler_idle_audit_start()) { unlock(f);return false; }
        idle_config_start=read_msr(0xe2);
        idle_apic_start=read_msr(0x1b);idle_misc_start=read_msr(0x1a0);
        for(unsigned i=0;i<3;i++) {
            for(unsigned j=0;j<4;j++) idle_topology[i][j]=0;
            if(idle_max_leaf>=11) cpuid_count(11,i,&idle_topology[i][0],&idle_topology[i][1],&idle_topology[i][2],&idle_topology[i][3]);
        }
        idle_auditing=true;
        if(mwait && (!idle_monitor || idle_leaf5[0]!=64 || idle_leaf5[1]!=64 ||
            (idle_leaf5[2]&3)!=3 || ((idle_leaf5[3]>>4)&15)==0 ||
            !(idle_misc_start&(1ull<<18)) || (idle_apic_start&0xd00)!=0x900 ||
            (deep && (!idle_arat || !timer_idle_wakeup_ready() ||
                ((idle_leaf5[3]>>8)&15)==0 || (idle_config_start&15)<2 || (idle_config_start&15)>8)) ||
#ifdef SRVROS_AIR71_CPU_WAKE
            !air71_idle_start(deep))) {
#else
            !scheduler_mwait_test_start(deep?0x10:0))) {
#endif
            struct scheduler_idle_audit ignored;scheduler_idle_audit_stop(&ignored);
            idle_auditing=false;unlock(f);return false;
        }
    }
    mwait_capture=mwait;deep_capture=deep;
    capture_count=0;capture_overflow=false;capture_last=timer_monotonic_us();
#ifdef SRVROS_AIR71_CPU_WAKE
    air71_wakes=(struct wake_counts){0};
    air71_wakes.hub.start_us=capture_last;
    air71_program.periodic=air71_program.periodic && timer_idle_wakeup_ready();
    air71_counting=idle_auditing;
#endif
    capturing=true;unlock(f);return true;
}
#ifdef SRVROS_AIR71_CPU_WAKE
static void report_inventory(void) {
    air71_delivery_report();
    const struct timer_probe *t=&air71_program;
    console_printf("cpu-program: v=1 lead_us=200 budget_us=50 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        t->period,t->refused,t->writes,t->expired,t->cost_sum,t->cost_max,t->min_lead,t->max_lead,
        t->fault,(uint64_t)t->periodic,(uint64_t)timer_idle_wakeup_ready());
    console_printf("cpu-inventory: v=1 valid=%u enabled_mask=%u disabled_slots=%u managed=1 mp_request=0 other_states=unknown\n",
        (uint64_t)air71_inventory.valid,(uint64_t)air71_inventory.enabled,(uint64_t)air71_inventory.disabled);
}
#endif
bool power_capture_start(void) {
    bool started=capture_start(false,false);
#ifdef SRVROS_AIR71_CPU_WAKE
    if(!started) report_inventory();
#endif
    return started;
}
bool power_capture_mwait_start(void) { return capture_start(true,false); }
bool power_capture_deep_start(void) {
    bool started=capture_start(true,true);
#ifdef SRVROS_AIR71_CPU_WAKE
    if (!started) report_inventory();
#endif
    return started;
}
bool power_capture_mwait_passed(void) { return mwait_passed; }
void power_capture_stop(void) {
    uint64_t f=lock();
    if(!capturing) { unlock(f);return; }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (mwait_capture) air71_idle_end();
    else air71_repeat_stop();
    air71_counting=false;
#endif
    capturing=false;unsigned count=capture_count;bool overflow=capture_overflow;
    bool audited=idle_auditing;struct scheduler_idle_audit final={0};uint64_t config_end=0;
    uint64_t apic_end=0,misc_end=0;
    bool tested=mwait_capture;struct scheduler_mwait_test mt={0};
    if(tested) {
#ifdef SRVROS_AIR71_CPU_WAKE
        mt=air71_idle.deep;
#else
        scheduler_mwait_test_stop(&mt);
#endif
        mwait_capture=false;
        mwait_passed=mt.attempts==SCHEDULER_MWAIT_ATTEMPTS && mt.returns==mt.attempts &&
            mt.hlt==SCHEDULER_MWAIT_ATTEMPTS && !mt.fault && mt.max_us &&
            mt.max_us<=SCHEDULER_MWAIT_LIMIT_US && mt.tick_end>mt.tick_begin &&
            mt.hint==(deep_capture?0x10u:0u) && (!deep_capture || (mt.tsc_ticks && timer_idle_wakeup_ready()));
    }
#ifdef SRVROS_AIR71_CPU_WAKE
    if (tested && (air71_idle.fault || air71_idle.stage!=4)) mwait_passed=false;
#endif
    if(audited) {
        scheduler_idle_audit_stop(&final);config_end=read_msr(0xe2);
        apic_end=read_msr(0x1b);misc_end=read_msr(0x1a0);idle_auditing=false;
        if(tested && (config_end!=idle_config_start || apic_end!=idle_apic_start || misc_end!=idle_misc_start)) mwait_passed=false;
    }
    unlock(f);
#ifdef SRVROS_AIR71_CPU_WAKE
    report_inventory();
    if (tested) air71_idle_report();
#endif
    /* The bootstrap caller owns start/stop; sampling cannot modify these
     * records after stop. Printing happens outside the IRQ-masked scope and
     * outside the measured phases, before workspace_log_stop persists them. */
    if(tested) console_printf("cpu-mwait: v=%u admitted=1 epoch=%u hint=%u ext=1 cap=32 limit_us=20000 tries=%u returns=%u max_us=%u fault=%u hlt=%u rechecks=%u tick_begin=%u tick_end=%u\n",
        (uint64_t)(deep_capture?2:1),mt.epoch,mt.hint,mt.attempts,mt.returns,mt.max_us,mt.fault,mt.hlt,mt.rechecks,mt.tick_begin,mt.tick_end);
    if(tested && deep_capture) console_printf("cpu-mwait-deep: v=1 epoch=%u arat=1 timer=%u tsc=%u core_c3=%u package_c3=%u\n",
        mt.epoch,(uint64_t)timer_idle_wakeup_ready(),mt.tsc_ticks,mt.core_c3_ticks,mt.package_c3_ticks);
    if(audited) {
        /* One compact record: bounded log tail is unchanged. Raw tuple order
         * is EAX,EBX,ECX,EDX; MSR pair order is start,end. */
        console_printf("cpu-idle-prereq: v=1 epoch=%u max=%u b0=%u,%u,%u,%u b1=%u,%u,%u,%u b2=%u,%u,%u,%u apic=%u,%u misc=%u,%u\n",
            final.epoch,(uint64_t)idle_max_leaf,
            (uint64_t)idle_topology[0][0],(uint64_t)idle_topology[0][1],(uint64_t)idle_topology[0][2],(uint64_t)idle_topology[0][3],
            (uint64_t)idle_topology[1][0],(uint64_t)idle_topology[1][1],(uint64_t)idle_topology[1][2],(uint64_t)idle_topology[1][3],
            (uint64_t)idle_topology[2][0],(uint64_t)idle_topology[2][1],(uint64_t)idle_topology[2][2],(uint64_t)idle_topology[2][3],
            idle_apic_start,apic_end,idle_misc_start,misc_end);
        console_printf("cpu-idle-audit: version=1 entry=sti-hlt-cli policy_writes=0 managed_cpus=1 other_cpus_known=0 monitor=%u leaf1_b=%u leaf5_a=%u leaf5_b=%u leaf5_c=%u leaf5_d=%u e2_start=%u e2_end=%u epoch=%u enters=%u returns=%u ready=%u\n",
            (uint64_t)idle_monitor,(uint64_t)idle_leaf1_b,(uint64_t)idle_leaf5[0],(uint64_t)idle_leaf5[1],(uint64_t)idle_leaf5[2],(uint64_t)idle_leaf5[3],idle_config_start,config_end,final.epoch,final.enters,final.returns,final.ready);
    }
    console_printf("cpu-load-power: retained=%u overflow=%u\n",(uint64_t)count,(uint64_t)overflow);
    console_printf("cpu-capture-format: v=2 idle=%u entry=%u\n",
        (uint64_t)(count && capture[0].idle.supported!=0),(uint64_t)audited);
    for(unsigned i=0;i<count;i++) {
        const struct power_snapshot *s=&capture[i];
#ifdef SRVROS_AIR71_CPU_WAKE
        if(audited) wake_report(i);
#endif
        console_printf("cpu-p2: i=%u v=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",(uint64_t)i,
            (uint64_t)s->state,(uint64_t)s->flags,(uint64_t)s->energy_shift,s->package_mw,s->active_mhz,(uint64_t)s->nominal_mhz,
            s->package_uj,s->sampled_us,s->interval_us,s->samples,s->rejected,s->raw.energy,s->raw.aperf,s->raw.mperf,s->sampled_us);
        if(s->idle.supported) {
            const struct power_idle_snapshot *d=&s->idle;
            console_printf("cpu-i2: i=%u v=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",(uint64_t)i,
                (uint64_t)d->supported,(uint64_t)d->valid,d->rejected,d->raw.us,d->interval_us,d->interval_tsc,d->raw.tsc_begin,d->raw.tsc_end,
                d->raw.ticks[0],d->basis_points[0],d->raw.ticks[1],d->basis_points[1],d->raw.ticks[2],d->basis_points[2],d->raw.ticks[3],d->basis_points[3],d->raw.ticks[4],d->basis_points[4],d->raw.ticks[5],d->basis_points[5],d->raw.ticks[6],d->basis_points[6],d->raw.ticks[7],d->basis_points[7],d->raw.ticks[8],d->basis_points[8],d->raw.ticks[9],d->basis_points[9]);
        }
        if(audited) console_printf("cpu-e2: i=%u v=%u,%u,%u,%u,%u\n",(uint64_t)i,s->sampled_us,s->idle_entry.epoch,s->idle_entry.enters,s->idle_entry.returns,s->idle_entry.ready);
    }
}
