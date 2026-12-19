/* Drive the diagnostic's actual transition and IRQ callback with fake MMIO. */
#define SRVROS_AIR71_CPU_WAKE
#define SRVROS_DELIVERY_HOST_TEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/src/arch/x86_64/lapic.c"

void arch_reboot_unattended(void) { __builtin_trap(); }
static unsigned scenario;
struct air71_pair_state air71_pair;
bool air71_pair_begin(uint64_t tick) {
    if (scenario==23 || air71_pair.target!=tick+2) return false;
    air71_pair.start=tick;
    return true;
}
bool air71_pair_credit(uint64_t tick) {
    assert(tick==air71_pair.start+1 && !air71_pair.credit);
    air71_pair.credit=1;
    return true;
}
static uint32_t registers[1024];
static uint64_t now,ticks;
static unsigned writes;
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
static uint32_t route;
static uint8_t mode;
static unsigned registered;
static uint8_t guard_read(uint8_t reg) {
    if (reg==0xb) return mode;
    if (reg==0xc) return scenario==17 ? 0x80 : 0x90;
    assert(reg==0xd);
    return 128;
}
static void guard_mode(uint8_t value) { mode=value; }
const struct acpi_interrupt_source_override *acpi_irq_override(uint8_t irq) {
    assert(irq==8); return NULL;
}
uint16_t irq_legacy_pic_mask(void) { return 0xffff; }
bool ioapic_read_gsi(uint32_t gsi,uint32_t *low,uint32_t *high) {
    assert(gsi==8); *low=route; *high=0; return true;
}
bool ioapic_prepare_gsi(uint32_t gsi,uint8_t vector,bool low,bool level) {
    assert(gsi==8 && vector==40 && !low && !level && registered);
    route=65536+40; return scenario!=21;
}
bool ioapic_mask_gsi(uint32_t gsi,bool masked) {
    assert(gsi==8);
    route=(route&255)+(masked ? 65536 : 0); return true;
}
bool ioapic_restore_masked_gsi(uint32_t gsi,uint32_t low,uint32_t high) {
    assert(gsi==8 && !high && low==65536 && (route&65536));
    route=low; return scenario!=20;
}
uint64_t irq_handler_register(uint8_t line,irq_handler_fn fn,void *ctx) {
    assert(line==8 && fn==guard_irq && !ctx);
    return registered=1;
}
bool irq_handler_remove(uint64_t token) {
    assert(token==1 && registered && route==65536 && mode==2);
    registered=0;return true;
}
static void rtc_edge(void) {
    assert(registered && mode==18 && route==40);
    ISR=256;
    assert(guard_irq(NULL));
    ISR=0;
}
static void guard_hlt(void) {
    assert(guard.edges==2 && delivery.armed && guard.waiting);
    air71_halt_frame(scenario==18 ? 40 : 32,0,(uintptr_t)air71_halt_resume+(scenario==19));
    if (scenario==18) { now+=990000;rtc_edge();return; }
    delivery_poll();
}
static void delivery_poll(void) {
    if (trial.armed) { now++; return; }
    if (guard.enabled && !delivery.count) {
        now+=10000;
        ticks++;
        if (air71_pair.request && scenario!=24) {
            air71_pair.request=0;
            air71_pair.target=ticks+2;
            CURRENT=62500;
        }
        if (scenario!=16 && now%1000000==0) rtc_edge();
        return;
    }
    if (delivery.armed) {
        if (scenario==4) { now+=100;return; }
        if (scenario==12) return; /* The independent spin limit must terminate. */
        if (ISR==1) {
            if (scenario!=22) now++;
            return;
        }
        assert(MODE==32 && INITIAL==(guard.entered ? 123750 : 48750));
        assert(delivery.budget==(guard.entered ? 20000 : 8000));
        if (guard.entered) now+=12000;
        now+=scenario==6 ? 7951 : 7800;
        CURRENT=0;
        ISR=scenario==5 ? 0 : 1;
    } else {
        if (scenario==9) { now+=100;return; }
        assert(MODE==(LAPIC_TIMER_PERIODIC|32) && INITIAL==62500);
        now+=scenario==8 ? 12000 : 10000;
        ISR=1;
    }
    if (air71_delivery_tick(++ticks,now)) ticks++;
    ISR=0;
}

static void reset(unsigned s) {
    air71_pair=(struct air71_pair_state){0};
    memset(&guard,0,sizeof(guard));
    mode=2;route=65536;registered=0;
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

static void repeated(unsigned fail) {
    reset(13);
    trial=(__typeof__(trial)){0};
    assert(air71_guarded_test());
    air71_pair.wake=air71_pair.target;
    air71_pair.expired=air71_pair.samples=air71_pair.preemptions=1;
    now=60000000;
    air71_repeat_sample(now,now,0,0,0);
    assert(trial.active && registered);
    for (unsigned i=1;i<=9;i++) {
        now+=1000000;
        rtc_edge();
        air71_repeat_sample(now,now,i*100000,0,0);
        if (i<9) assert(!air71_repeat_arm(ticks));
    }
    assert(!air71_pair.request && trial.n==2);
    CURRENT=62500;
    IRR=1;
    assert(!air71_repeat_arm(ticks));
    IRR=0;
    for (unsigned i=0;i<3;i++) {
        assert(air71_repeat_arm(ticks) && INITIAL==123750);
        if (fail==4) {
            air71_halt_frame(40,0,0);
            assert(!trial.armed && !trial.skips);
            break;
        }
        CURRENT=0;ISR=1;
        now+=19800;
        assert(air71_repeat_tick(++ticks,now,true));
        ISR=0;
        ticks++;
        air71_repeat_expiry(ticks,fail!=8);
        assert(!air71_repeat_arm(ticks));
        now+=fail==7 ? 12000 : 10000;
        assert(!air71_repeat_tick(++ticks,now,false));
        if (fail) break;
    }
    assert(trial.fault==fail && !trial.armed && timer_idle_wakeup_ready());
    if (fail) assert(!air71_repeat_arm(ticks));
    else assert(trial.skips==3 && trial.expired==3 && trial.irq==6);
    air71_repeat_stop();
    assert(!registered && trial.clean && guard.edges==2 && mode==2);
}

int main(void) {
    repeated(0);repeated(4);repeated(7);repeated(8);
    puts("PASS repeated HLT, RTC cleanup, unrelated wake, late periodic return and wrong expiry");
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
    reset(13);
    assert(air71_guarded_test() && guard.clean && !guard.fault && !delivery.fault);
    assert(guard.entered && guard.resume && guard.vector==32 && guard.returned==20001);
    assert(guard.edges==2 && guard.gap==1000000 && guard.age==10000 && !registered);
    assert(air71_pair.aligned==20000 && air71_pair.credit && air71_pair.follow==air71_pair.start+5);
    reset(22);
    assert(air71_guarded_test() && !air71_pair.credit && air71_pair.aligned<20000);
    reset(23);
    assert(air71_guarded_test() && !air71_pair.credit && !guard.entered && !writes);
    reset(24);
    assert(air71_guarded_test() && !air71_pair.request && !writes && guard.fault==3);
    assert(!air71_backup_start());
    reset(13);assert(air71_guarded_test() && !guard.fault);
    air71_pair.wake=air71_pair.target;
    air71_pair.expired=air71_pair.samples=air71_pair.preemptions=1;
    assert(air71_backup_start() && !air71_backup_ready());
    now+=1000000;rtc_edge();now+=1000000;rtc_edge();
    assert(air71_backup_ready() && !air71_pair.request && !trial.active);
    now+=1100000;assert(!air71_backup_ready());
    assert(air71_backup_stop()==2 && guard.clean && mode==2 && !registered);
    reset(14);mode=0x22;
    assert(air71_guarded_test() && guard.fault==2 && !writes && mode==0x22);
    reset(15);route=40;
    assert(air71_guarded_test() && guard.fault==2 && !writes && route==40);
    for (unsigned i=16;i<=21;i++) {
        reset(i);
        assert(air71_guarded_test()==(i!=20));
        assert(guard.fault==(i==21 ? 2 : i==20 ? 5 : i>=18 ? 4 : 3));
        assert(route==65536 && mode==2 && timer_idle_wakeup_ready());
        if (i==18 || i==19) assert(!air71_pair.credit);
        if (i==18) assert(delivery.fault==4 && delivery.subsequent==3 && !delivery.delivered);
        if (i==19) assert(!delivery.fault && !guard.resume);
        if (i!=20) assert(!registered);
    }
    puts("PASS RTC qualification, route ownership, HLT resume, backup wake and cleanup");
    puts("PASS one-shot vector identity, pending refusal, timeout, stalled clock, rearm and verification");
}
