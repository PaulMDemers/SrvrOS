/* CPU0 startup only, between timer proof and service admission. The same
 * vector goes through normal tick accounting, EOI and preemption exactly once.
 * Guarded HLT uses RTC backup. Qualification and recovery poll with IF set. */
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

static bool restore_periodic(void) {
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_MASKED|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,0);
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_PERIODIC|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,idle_timer_count);
    return timer_idle_wakeup_ready();
}

static void delivery_restore(void) {
    delivery.armed=0;
    delivery.restored=restore_periodic();
}

static bool program_one_shot(uint32_t count) {
    struct lapic_vector_state state;
    delivery_write(LAPIC_LVT_TIMER_OFFSET,LAPIC_TIMER_MASKED|32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,0);
    delivery_write(LAPIC_LVT_TIMER_OFFSET,32);
    delivery_write(LAPIC_TIMER_INITIAL_COUNT_OFFSET,count);
    uint32_t left=lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4];
    return left && left<=count && lapic[LAPIC_LVT_TIMER_OFFSET/4]==32 &&
        lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==count &&
        lapic_vector_snapshot(32,&state) && !state.bits;
}

static void repeat_interrupt(uint64_t vector);
#include "air71_halt.inc"
#include "air71_repeat.inc"

/* Entered with interrupts masked, before the normal EOI. No logging here. */
bool air71_delivery_tick(uint64_t tick,uint64_t stamp) {
    bool credit=false;
    if (delivery.armed) {
        struct lapic_vector_state state;
        bool exact=lapic_vector_snapshot(32,&state) && state.bits==1 &&
            lapic[LAPIC_LVT_TIMER_OFFSET/4]==32 &&
            lapic[LAPIC_TIMER_INITIAL_COUNT_OFFSET/4]==delivery.count &&
            !lapic[LAPIC_TIMER_CURRENT_COUNT_OFFSET/4] && tick==delivery.before_tick+1;
        delivery.elapsed=stamp-delivery.start;
        if (!exact) delivery.fault=5;
        else if (delivery.elapsed>=delivery.budget ||
                 delivery.budget-delivery.elapsed<AIR71_COST_LIMIT_US ||
                 delivery.budget-delivery.elapsed>AIR71_LEAD_US+AIR71_COST_LIMIT_US) delivery.fault=6;
        /* Arrive early, but never advance scheduler time before the
         * original second boundary. Bound the final wait independently. */
        uint64_t boundary=stamp;
        if (guard.entered && !delivery.fault && guard.resume && guard.vector==32 &&
            guard.edges==2 && !guard.invalid) {
            for (unsigned i=0;i<50000 && boundary-delivery.start<delivery.budget;i++) {
                delivery_poll();
                boundary=timer_monotonic_us();
            }
            air71_pair.aligned=boundary-delivery.start;
            if (air71_pair.aligned>=delivery.budget && air71_pair.aligned-delivery.budget<=50)
                credit=air71_pair_credit(tick);
        }
        delivery_restore();
        delivery.rearm=timer_monotonic_us()-boundary;
        if (!delivery.fault && (!delivery.restored || delivery.rearm>AIR71_COST_LIMIT_US)) delivery.fault=7;
        delivery.last_stamp=boundary;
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
        if (delivery.subsequent==3) air71_pair.follow=tick;
    }
    return credit;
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
    if (guard.enabled) {
        if (delivery.budget<9000 || !air71_pair_begin(delivery.before_tick)) {
            delivery.fault=2;
            delivery_unlock();
            return true;
        }
        delivery.budget+=10000;
    }
    delivery.count=air71_count(idle_timer_count,delivery.start+delivery.budget,delivery.start);
    if (!delivery.count) {
        delivery.fault=2;
        delivery_unlock();
        return true;
    }
    bool ok=program_one_shot(delivery.count);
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
    repeat_report();
    guard_report();
    console_printf("cpu-delivery: v=1 counts=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
        delivery.count,delivery.budget,delivery.cost,(uint64_t)delivery.delivered,delivery.elapsed,
        delivery.rearm,delivery.restored,(uint64_t)delivery.subsequent,delivery.first_period,
        delivery.last_period,(uint64_t)delivery.fault);
}
