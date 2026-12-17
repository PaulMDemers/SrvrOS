/* Drive the diagnostic's actual transition and IRQ callback with fake MMIO. */
#define SRVROS_AIR71_CPU_WAKE
#define SRVROS_DELIVERY_HOST_TEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/src/arch/x86_64/lapic.c"

static uint32_t registers[1024];
static uint64_t now,ticks;
static unsigned writes,scenario;
#define REG(offset) registers[(offset)/4]
#define MODE REG(LAPIC_LVT_TIMER_OFFSET)
#define CURRENT REG(LAPIC_TIMER_CURRENT_COUNT_OFFSET)
#define INITIAL REG(LAPIC_TIMER_INITIAL_COUNT_OFFSET)
#define ISR REG(0x110)
#define IRR REG(0x210)

bool timer_reference_ready(void) { return true; }
uint64_t timer_ticks(void) { return ticks; }
uint64_t timer_monotonic_us(void) { return now; }

static void delivery_write(uint32_t offset,uint32_t value) {
    assert(offset==LAPIC_LVT_TIMER_OFFSET || offset==LAPIC_TIMER_INITIAL_COUNT_OFFSET);
    writes++;
    REG(offset)=value;
    if (offset==LAPIC_TIMER_INITIAL_COUNT_OFFSET) {
        CURRENT=value;
        if (value && MODE==32) {
            if (scenario==3) now+=51;
            if (scenario==10) CURRENT=0;
        }
        if (value && MODE==(LAPIC_TIMER_PERIODIC|32)) {
            now+=scenario==7 ? 55 : 1;
            if (scenario==11) CURRENT=0;
        }
    }
}
static void delivery_poll(void) {
    if (delivery.armed) {
        if (scenario==4) { now+=100;return; }
        if (scenario==12) return; /* The independent spin limit must terminate. */
        assert(MODE==32 && INITIAL==48750 && delivery.budget==8000);
        now+=scenario==6 ? 7951 : 7800;
        CURRENT=0;
        ISR=scenario==5 ? 0 : 1;
    } else {
        if (scenario==9) { now+=100;return; }
        assert(MODE==(LAPIC_TIMER_PERIODIC|32) && INITIAL==62500);
        now+=scenario==8 ? 12000 : 10000;
        ISR=1;
    }
    air71_delivery_tick(++ticks,now);
    ISR=0;
}

static void reset(unsigned s) {
    scenario=s;
    memset(registers,0,sizeof(registers));
    memset(&delivery,0,sizeof(delivery));
    lapic=registers;
    idle_timer_count=62500;
    MODE=LAPIC_TIMER_PERIODIC|32;
    INITIAL=idle_timer_count;
    CURRENT=50000;
    REG(LAPIC_TIMER_DIVIDE_OFFSET)=3;
    air71_program=(struct timer_probe){.period=62500,.refused=2,.writes=8,.expired=8,
        .min_lead=199,.max_lead=200,.cost_max=1,.periodic=true};
    now=100000;ticks=6;writes=0;
}

int main(void) {
    reset(0);
    assert(air71_delivery_test() && !delivery.fault && delivery.delivered==1 && writes==8);
    assert(delivery.elapsed==7800 && delivery.rearm==1 && delivery.subsequent==3 && ticks==10);
    assert(delivery.first_period==10001 && delivery.last_period==10000);
    assert(!delivery.armed && timer_idle_wakeup_ready());
    reset(1);air71_program.fault=7;
    assert(air71_delivery_test() && delivery.fault==1 && !writes);
    reset(1);IRR=1;
    assert(air71_delivery_test() && delivery.fault==1 && !writes);
    reset(2);CURRENT=30000;
    assert(air71_delivery_test() && delivery.fault==2 && !writes);
    for (unsigned i=3;i<=12;i++) {
        reset(i);
        bool ok=air71_delivery_test();
        assert(ok==(i!=9 && i!=11));
        unsigned expected=i==10 ? 3 : i==11 ? 9 : i==12 ? 4 : i;
        assert(delivery.fault==expected && !delivery.armed);
        assert(MODE==(LAPIC_TIMER_PERIODIC|32) && INITIAL==62500);
        if (ok) assert(delivery.subsequent==3 && timer_idle_wakeup_ready());
    }
    puts("PASS one-shot vector identity, pending refusal, timeout, stalled clock, rearm and verification");
}
