/* CPU0, IF clear. Four recovery windows, periodic / paired / paired /
 * periodic. The power worker supplies the boundaries and RAPL samples. */
#include <srvros/arch.h>
struct repeat_point {
    uint64_t us,energy,ticks,irq,wakes,timer,skips,expired,edges;
};
static struct {
    struct repeat_point points[5];
    struct rtc_guard saved;
    uint64_t irq,tries,skips,expired,edges,max_arm,max_rearm,max_lag;
    uint64_t target,count,deadline,follow;
    unsigned n,fault;
    bool active,armed,clean;
} trial;

static void repeat_restore(void) {
    trial.armed=false;
    if (!restore_periodic()) {
        trial.fault=6;
        if (!restore_periodic()) arch_reboot_unattended();
    }
}

/* An unrelated wake must cancel the countdown before it can schedule
 * another thread. Do not credit the omitted tick on this path. */
static void repeat_interrupt(uint64_t vector) {
    if (trial.armed && vector!=32) {
        trial.fault=4;
        repeat_restore();
    }
}

/* Separate lifetime from the v35 repeat test. No suppression while
 * qualifying MWAIT. Reuse the IRQ8 route and restoration checks. */
static struct rtc_guard mwait_saved;
static bool backup_active;
bool air71_backup_start(void) {
    if (backup_active || trial.active || !guard.clean || guard.fault || delivery.fault ||
        !delivery.delivered || !air71_pair.credit || !air71_pair.expired ||
        air71_pair.wake!=air71_pair.target || air71_pair.samples!=1 ||
        air71_pair.preemptions!=1 || air71_pair.follow!=air71_pair.target+3 ||
        !timer_idle_wakeup_ready()) return false;
    mwait_saved=guard;
    guard=(struct rtc_guard){0};
    backup_active=true;
    if (guard_start()) return true;
    air71_backup_stop();
    return false;
}
bool air71_backup_ready(void) {
    return backup_active && !guard.invalid && guard.edges>=2 && guard.gap>=990000 &&
        guard.gap<=1010000 && timer_monotonic_us()-guard.last<=1010000 &&
        guard_route(40) && guard_read(0xb)==(guard.saved|0x10) && timer_idle_wakeup_ready();
}
uint64_t air71_backup_stop(void) {
    if (!backup_active) return 0;
    uint64_t edges=guard.edges;
    if (!guard_stop() || !timer_idle_wakeup_ready()) arch_reboot_unattended();
    guard=mwait_saved;
    backup_active=false;
    return edges;
}

void air71_repeat_sample(uint64_t us,uint64_t age,uint32_t energy,uint64_t wakes,uint64_t timer) {
    if (age<60000000 || trial.n==5 || trial.fault) return;
    if (!trial.active) {
        if (!guard.clean || guard.fault || delivery.fault || !delivery.delivered ||
            !air71_pair.credit || !air71_pair.expired || air71_pair.wake!=air71_pair.target ||
            air71_pair.samples!=1 || air71_pair.preemptions!=1 ||
            air71_pair.follow!=air71_pair.target+3 || !timer_idle_wakeup_ready()) {
            trial.fault=1;
            return;
        }
        trial.saved=guard;
        guard=(struct rtc_guard){0};
        trial.active=true;
        if (!guard_start()) {
            trial.fault=2;
            air71_repeat_stop();
            return;
        }
    }
    if (age<63000000+6000000ull*trial.n) return;
    if (guard.invalid || guard.edges<2 || guard.gap<990000 || guard.gap>1010000 ||
        us-guard.last>1010000 || !guard_route(40)) {
        trial.fault=2;
        return;
    }
    trial.points[trial.n++]=(struct repeat_point){us,energy,timer_ticks(),trial.irq,
        wakes,timer,trial.skips,trial.expired,guard.edges};
}

bool air71_repeat_arm(uint64_t tick) {
    if (!trial.active || (trial.n!=2 && trial.n!=3) || trial.fault || trial.armed ||
        trial.follow || trial.tries>=512 || trial.expired!=trial.skips) return false;
    struct lapic_vector_state state;
    if (guard.invalid || guard.edges<2 || guard.gap<990000 || guard.gap>1010000 ||
        !guard_route(40) || !guard_vector(0) || guard_read(0xb)!=(guard.saved|0x10) ||
        !timer_idle_wakeup_ready() || !lapic_vector_snapshot(32,&state) || state.bits) return false;
    uint64_t start=timer_monotonic_us();
    if (start-guard.last>950000 || start-trial.points[1].us>12000000) return false;
    uint64_t left=(uint64_t)lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4]*10000/idle_timer_count;
    if (left<8000 || left>10000) return false;
    trial.deadline=start+left+10000;
    trial.count=air71_count(idle_timer_count,trial.deadline,start);
    if (!trial.count) return false;
    trial.target=tick+2;
    trial.tries++;
    bool ok=program_one_shot(trial.count);
    uint64_t cost=timer_monotonic_us()-start;
    if (cost>trial.max_arm) trial.max_arm=cost;
    if (!ok || cost>AIR71_COST_LIMIT_US) {
        trial.fault=3;
        repeat_restore();
        return false;
    }
    trial.armed=true;
    return true;
}

bool air71_repeat_tick(uint64_t tick,uint64_t stamp,bool resumed) {
    if (!trial.active) return false;
    trial.irq++;
    if (trial.follow) {
        uint64_t gap=stamp-trial.follow;
        if (gap<9000 || gap>11000 || !timer_idle_wakeup_ready()) trial.fault=7;
        trial.follow=0;
    }
    if (!trial.armed) return false;
    struct lapic_vector_state state;
    bool exact=resumed && tick+1==trial.target && lapic_vector_snapshot(32,&state) &&
        state.bits==1 && lapic[LAPIC_LVT_TIMER_OFFSET/4]==32 &&
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==trial.count &&
        !lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
    uint64_t lead=trial.deadline-stamp, boundary=stamp;
    if (!exact || lead<50 || lead>250) trial.fault=4;
    if (!trial.fault) {
        for (unsigned i=0;i<50000 && boundary<trial.deadline;i++) {
            delivery_poll();
            boundary=timer_monotonic_us();
        }
        uint64_t lag=boundary-trial.deadline;
        if (lag>50) trial.fault=5;
        else if (lag>trial.max_lag) trial.max_lag=lag;
    }
    repeat_restore();
    uint64_t cost=timer_monotonic_us()-boundary;
    if (cost>trial.max_rearm) trial.max_rearm=cost;
    if (cost>AIR71_COST_LIMIT_US) trial.fault=6;
    if (trial.fault) return false;
    trial.follow=boundary;
    trial.skips++;
    return true;
}

void air71_repeat_expiry(uint64_t now,bool matched) {
    if (!matched || now!=trial.target || trial.skips!=trial.expired+1) trial.fault=8;
    else trial.expired++;
}

void air71_repeat_stop(void) {
    if (!trial.active) return;
    if (trial.armed) { trial.fault=9; repeat_restore(); }
    if (trial.follow || trial.expired!=trial.skips || guard.invalid) trial.fault=9;
    trial.edges=guard.edges;
    trial.clean=guard_stop() && timer_idle_wakeup_ready();
    if (!trial.clean) arch_reboot_unattended();
    guard=trial.saved;
    trial.active=false;
}

static void repeat_report(void) {
    console_printf("cpu-repeat: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        (uint64_t)trial.n,trial.tries,trial.skips,trial.expired,trial.edges,trial.max_arm,
        trial.max_rearm,trial.max_lag,(uint64_t)trial.clean,(uint64_t)trial.fault);
    for (unsigned i=0;i<trial.n;i++) {
        const struct repeat_point *p=&trial.points[i];
        console_printf("cpu-window: i=%u counts=%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            (uint64_t)i,p->us,p->energy,p->ticks,p->irq,p->wakes,p->timer,p->skips,p->expired,p->edges);
    }
}
