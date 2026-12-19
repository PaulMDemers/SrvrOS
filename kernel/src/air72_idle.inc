/* Private connected comparison. Only the BSP runs scheduler code. All
 * changes to this state happen with interrupts masked, including the last
 * accounting write before a pending interrupt is allowed to schedule. */
#include "../diagnostics/air72_park.h"
#include "arch/x86_64/lapic.h"

struct idle_window {
    uint64_t hlt,attempts,pending,total,peak,begin,tick;
    bool expect_tick;
};
static struct {
    struct idle_window rows[4];
    unsigned phase,reason;
    bool active,failed;
} boot_idle;

void air72_idle_cancel(void) {
    uint64_t flags=irq_save();
    boot_idle.active=false;
    boot_idle.failed=true;
    irq_restore(flags);
}

bool air72_idle_edge(unsigned phase,bool end) {
    uint64_t flags=irq_save();
    bool ok=!boot_idle.failed && phase<4 && boot_idle.phase==phase &&
        boot_idle.active==end && !mwait_active && !idle_audit_active &&
        idle_thread<thread_capacity && timer_idle_wakeup_ready();
    if(ok) {
        struct idle_window *w=&boot_idle.rows[phase];
        if(!end) {
            w->begin=timer_monotonic_us();
            w->tick=timer_ticks();
        } else {
            ok=(phase==1 || phase==2) ?
                (w->pending>=1000 && w->pending<=w->attempts && w->total) :
                (w->hlt>=1000 && !w->attempts);
            if(ok)boot_idle.phase++;
        }
    }
    boot_idle.active=ok && !end;
    if(!ok && !boot_idle.reason)boot_idle.reason=end?2:1;
    boot_idle.failed=!ok;
    irq_restore(flags);
    return ok;
}

static bool idle_fallback(unsigned reason) {
    boot_idle.reason=reason;
    boot_idle.failed=true;
    boot_idle.active=false;
    return false;
}

static bool boot_idle_step(void) {
    if(!boot_idle.active)return false;
    struct idle_window *w=&boot_idle.rows[boot_idle.phase];
    if(current_thread!=idle_thread || switching || s3_parked ||
       mwait_active || idle_audit_active || timer_monotonic_us()-w->begin>40000000)
        return idle_fallback(3);
    if(boot_idle.phase==0 || boot_idle.phase==3 || io_depth) {
        w->hlt++;
        return false;
    }
    if(w->attempts>=8192 || !timer_idle_wakeup_ready())return idle_fallback(4);
    uint64_t tick=timer_ticks();
    if(tick<w->tick || (w->expect_tick && tick==w->tick))
        return idle_fallback(5);
    w->tick=tick;
#ifdef SRVROS_AIR72_IDLE_HOST
    test_monitor();
#else
    __asm__ volatile("monitor"::"a"(mwait_line),"c"(0),"d"(0):"memory");
#endif
    if(has_ready_thread_except(current_thread))return true;
    uint64_t before=timer_monotonic_us();
#ifdef SRVROS_AIR72_IDLE_HOST
    test_wait();
#else
    __asm__ volatile("mwait"::"a"(0x10),"c"(1):"memory");
#endif
    uint64_t elapsed=timer_monotonic_us()-before;
    struct lapic_vector_state state;
    w->attempts++;
    if(elapsed>w->peak)w->peak=elapsed;
    if(elapsed>SCHEDULER_MWAIT_LIMIT_US || !lapic_vector_snapshot(32,&state) || (state.bits&~2u)) {
        idle_fallback(6);
    } else {
        w->expect_tick=state.bits==2;
        w->pending+=w->expect_tick;
        w->total+=elapsed;
    }
#ifdef SRVROS_AIR72_IDLE_HOST
    test_dispatch();
#else
    __asm__ volatile("sti; nop; cli":::"memory");
#endif
    return true;
}

void air72_idle_report(void) {
    if(boot_idle.phase<4) {
        const struct idle_window *incomplete=&boot_idle.rows[boot_idle.phase];
        console_printf("air72-idle: incomplete=%u reason=%u hlt=%u attempts=%u pending=%u peak_us=%u\n",
            (uint64_t)boot_idle.phase,(uint64_t)boot_idle.reason,incomplete->hlt,
            incomplete->attempts,incomplete->pending,incomplete->peak);
    }
    for(unsigned i=0;i<boot_idle.phase;i++) {
        const struct idle_window *w=&boot_idle.rows[i];
        console_printf("air72-idle: phase=%u hlt=%u attempts=%u pending=%u total_us=%u peak_us=%u\n",
            (uint64_t)i,w->hlt,w->attempts,w->pending,w->total,w->peak);
    }
}
