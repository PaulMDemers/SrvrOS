/* Use the scheduler fixture without modifying its shared test entry point. */
#define SRVROS_AIR71_CPU_WAKE
#define main scheduler_fixture_main
#include "test_io_scheduler.c"
#undef main

static void observe_switch(struct scheduler_context *old,struct scheduler_context *next) {
    assert(old==&threads[0].context && next==&threads[1].context);
    assert(current_thread==1 && threads[1].state==THREAD_RUNNING);
    air71_pair_return(timer_ticks());
}

int main(void) {
    initialized=true;
    clock_us=100000;
    threads[0].state=THREAD_RUNNING;
    threads[1].state=THREAD_BLOCKED;
    threads[1].identity=42;
    threads[1].usb_wait=true;
    threads[1].blocked_deadline_ticks=12;
    air71_pair.target=12;
    threads[2].state=THREAD_READY;
    assert(!air71_pair_begin(10));
    threads[2].state=THREAD_BLOCKED;
    threads[2].blocked_deadline_ticks=11;
    assert(!air71_pair_begin(10));
    threads[2].blocked_deadline_ticks=13;
    preempt_tick_accumulator=1;
    assert(!air71_pair_begin(10));
    preempt_tick_accumulator=0;
    io_services_enabled=true;
    assert(!air71_pair_begin(10));
    io_services_enabled=false;
    assert(air71_pair_begin(10));
    assert(!air71_pair_credit(12) && air71_pair_credit(11) && !air71_pair_credit(11));
    assert(preempt_tick_accumulator==1 && !sampled_ticks);
    clock_us+=20000;
    /* Only the final machine stack swap is simulated. */
    extra_context_switch=observe_switch;
    preempt_tick(false);
    assert(preemption_count==1 && !preempt_tick_accumulator && sampled_ticks==1);
    assert(threads[1].state==THREAD_RUNNING && threads[2].state==THREAD_BLOCKED);
    assert(air71_pair.expired && air71_pair.samples==1 && air71_pair.preemptions==1);
    assert(air71_pair.wake==12);
    puts("PASS paired timer credit, quantum, deadline veto and USB timeout");
    return 0;
}
