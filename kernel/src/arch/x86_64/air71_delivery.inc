/* CPU0 startup only, between timer proof and service admission. The same
 * vector goes through normal tick accounting, EOI and preemption exactly once.
 * The bootstrap thread spins with interrupts enabled, never HLTs on a test
 * timer, and can restore periodic operation without receiving an IRQ. */
static struct {
    uint64_t count, budget, cost, elapsed, rearm, restored, first_period, last_period;
    uint64_t start, before_tick, last_stamp;
    unsigned fault;
    volatile unsigned armed, delivered, subsequent;
} delivery;

#ifdef SRVROS_DELIVERY_HOST_TEST
static void delivery_poll(void);
static void delivery_write(uint32_t offset,uint32_t value);
static uint64_t delivery_lock(void) { return 512; }
static void delivery_unlock(void) {}
#else
static inline void delivery_poll(void) { __asm__ volatile("pause" ::: "memory"); }
static inline void delivery_write(uint32_t offset,uint32_t value) { lapic[offset/4]=value; }
static inline uint64_t delivery_lock(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
    return flags;
}
static inline void delivery_unlock(void) { __asm__ volatile("sti" ::: "memory"); }
#endif

static void delivery_restore(void) {
    delivery.armed=0;
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_MASKED|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,0);
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_PERIODIC|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,idle_timer_count);
    delivery.restored=timer_idle_wakeup_ready();
}

#include "air71_halt.inc"

/* Entered with interrupts masked, before the normal EOI. No logging here. */
void air71_delivery_tick(uint64_t tick,uint64_t stamp) {
    if (delivery.armed) {
        struct lapic_vector_state state;
        bool exact=lapic_vector_snapshot(32,&state) && state.bits==1 &&
            lapic[LAPIC_LVT_TIMER_OFFSET/4]==32 &&
            lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==delivery.count &&
            !lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4] && tick==delivery.before_tick+1;
        delivery_restore();
        uint64_t end=timer_monotonic_us();
        delivery.elapsed=stamp-delivery.start;
        delivery.rearm=end-stamp;
        if (!exact) delivery.fault=5;
        else if (delivery.elapsed>=delivery.budget ||
                 delivery.budget-delivery.elapsed<AIR71_COST_LIMIT_US ||
                 delivery.budget-delivery.elapsed>AIR71_LEAD_US+AIR71_COST_LIMIT_US) delivery.fault=6;
        else if (!delivery.restored || delivery.rearm>AIR71_COST_LIMIT_US) delivery.fault=7;
        delivery.last_stamp=stamp;
        delivery.delivered=1;
    } else if (delivery.restored && delivery.subsequent<3) {
        if (delivery.last_stamp) {
            uint64_t gap=stamp-delivery.last_stamp;
            if (!delivery.subsequent) delivery.first_period=gap;
            delivery.last_period=gap;
            if (!delivery.fault && (gap<9000 || gap>11000 || !timer_idle_wakeup_ready()))
                delivery.fault=8;
        }
        delivery.last_stamp=stamp;
        delivery.subsequent++;
    }
}

static void delivery_wait(bool periodic,uint64_t limit) {
    uint64_t start=timer_monotonic_us();
    for (unsigned n=0;n<1000000;n++) {
        if (periodic ? delivery.subsequent>=3 : !delivery.armed) break;
        if (timer_monotonic_us()-start>=limit) break;
        delivery_poll();
    }
}

bool air71_delivery_test(void) {
    uint64_t flags=delivery_lock();
    if (!(flags&512)) { delivery.fault=1; return false; }
    struct lapic_vector_state state;
    if (!air71_probe_ok(&air71_program) || !timer_idle_wakeup_ready() ||
        !lapic_vector_snapshot(32,&state) || state.bits || delivery.count) {
        delivery.fault=1;
        delivery_unlock();
        return true; /* Refuse before the first write. */
    }
    if (guard.enabled && !guard_ready()) {
        guard.fault=3;
        delivery.fault=1;
        delivery_unlock();
        return true;
    }
    delivery.before_tick=timer_ticks();
    delivery.start=timer_monotonic_us();
    uint32_t current=lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
    delivery.budget=(uint64_t)current*10000/idle_timer_count;
    if (current>idle_timer_count || delivery.budget<5000) {
        delivery.fault=2;
        delivery_unlock();
        return true;
    }
    delivery.count=air71_count(idle_timer_count,delivery.start+delivery.budget,delivery.start);
    if (!delivery.count) {
        delivery.fault=2;
        delivery_unlock();
        return true;
    }
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_MASKED|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,0);
    delivery_write(LAPIC_LVT_TIMER_OFFSET,32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,delivery.count);
    uint32_t left=lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
    bool ok=left && left<=delivery.count && lapic[LAPIC_LVT_TIMER_OFFSET/4]==32 &&
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==delivery.count &&
        lapic_vector_snapshot(32,&state) && !state.bits;
    delivery.cost=timer_monotonic_us()-delivery.start;
    if (!ok || delivery.cost>AIR71_COST_LIMIT_US) {
        delivery.fault=3;
        delivery_restore();
    } else {
        delivery.armed=1;
        if (guard.enabled) guard_sleep();
    }
    delivery_unlock();
    delivery_wait(false,12000);
    delivery_lock();
    if (delivery.armed) {
        delivery.fault=4;
        delivery_restore();
    }
    delivery_unlock();
    delivery_wait(true,45000);
    delivery_lock();
    bool running=delivery.restored && delivery.subsequent==3 && timer_idle_wakeup_ready();
    if (!running) {
        delivery.fault=9;
        delivery_restore();
    }
    delivery_unlock();
    return running;
}

void air71_delivery_report(void) {
    guard_report();
    console_printf("cpu-delivery: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        delivery.count,delivery.budget,delivery.cost,(uint64_t)delivery.delivered,delivery.elapsed,
        delivery.rearm,delivery.restored,(uint64_t)delivery.subsequent,delivery.first_period,
        delivery.last_period,(uint64_t)delivery.fault);
}
