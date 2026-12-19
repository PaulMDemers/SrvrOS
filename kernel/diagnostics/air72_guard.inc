/* Before radio attach, qualify the existing 100 Hz timer under interrupt
 * break MWAIT. APIC 2 supplies an independent monitored store. It cannot
 * be cancelled until the boot processor has returned from its wait. */
#include "../src/arch/x86_64/lapic.h"
_Static_assert(offsetof(struct slot,cancel)==272 && offsetof(struct slot,event)==320,
               "guard mailbox layout");

static struct {
    uint64_t dry,peak,elapsed,early,rounds,fires;
    bool passed;
} guard;

static bool guard_round(unsigned index,unsigned round) {
    struct slot *s=&slots[index];
    uint64_t command=257+round;
    if(!admission.vm && (!timer_idle_wakeup_ready() || read64(0xe2)!=coord_config))return false;
    put(&s->event,0);
    uint64_t start=timer_monotonic_us();
    if(!wait_value(s,false,command,&max[index],NULL,true))return false;
    bool pending=false;
    if(round && !admission.vm) {
        struct lapic_vector_state state;
        /* Interrupts are masked. A pending vector breaks MWAIT via ECX=1.
         * A monitored store arriving before MONITOR is caught by recheck. */
        __asm__ volatile("monitor"::"a"(&s->event),"c"(0),"d"(0):"memory");
        if(get(&s->event) || get(&s->fault))return false;
        __asm__ volatile("mwait"::"a"(round<=32?0:0x10),"c"(1):"memory");
        pending=lapic_vector_snapshot(32,&state) && state.bits==2;
        if(!pending)guard.early++;
    }
    if(round)put(&s->cancel,command);
    uint64_t event=0;
    for(unsigned spin=0;spin<1000000;spin++) {
        event=get(&s->event);
        if(event || get(&s->fault))break;
        if(!(spin&255) && timer_monotonic_us()-start>AP_PROBE_LIMIT_US)return false;
        __asm__ volatile("pause");
    }
    uint64_t elapsed=timer_monotonic_us()-start;
    if(get(&s->fault) || elapsed>AP_PROBE_LIMIT_US)return false;
    if(!round) {
        guard.dry=elapsed;
        return event==command && (admission.vm || (elapsed>=2900 && elapsed<=6000));
    }
    if(event==command)guard.fires++;
    if(event!=command+1024 || (!admission.vm && elapsed>=16000))return false;
    guard.rounds++;
    if(elapsed>guard.peak)guard.peak=elapsed;
    guard.elapsed+=elapsed;
    return true;
}

static bool guard_prove(void) {
    unsigned index=0;
    while(index<count && info[index]->lapic_id!=2)index++;
    if(index==count)return false;
    console_write("Air7,2    Checking timer wake with a secondary processor backup.\n");
    console_sync();
    uint64_t ticks=timer_ticks(),prior=0;
    for(unsigned round=0;round<=64;round++) {
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        bool ok=guard_round(index,round);
        if(flags&(1ull<<9))__asm__ volatile("sti; nop":::"memory");
        if(!ok)return false;
        /* Require at least 24 observed timer wakes per hint, allowing
         * unrelated interrupts to wake the processor ahead of a tick. */
        if(!admission.vm && (round==32 || round==64)) {
            if(guard.early-prior>8 || timer_ticks()-ticks<24)return false;
            prior=guard.early;
            ticks=timer_ticks();
        }
    }
    guard.passed=admission.vm || (timer_idle_wakeup_ready() && read64(0xe2)==coord_config);
    return guard.passed;
}
