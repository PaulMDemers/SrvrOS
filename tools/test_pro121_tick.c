#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void pro121_startup_report(void) {}
static uint64_t ticks;
static bool ready;
static uint64_t timer_ticks(void) { return ticks; }
static uint64_t timer_monotonic_us(void) { return 1+ticks*10000; }
static bool timer_idle_wakeup_ready(void) { return ready; }
static void console_printf(const char *fmt,...) {
    va_list args;
    va_start(args,fmt);
    for(;*fmt;fmt++) {
        if(*fmt=='%') {
            assert(*++fmt=='u');
            printf("%llu",(unsigned long long)va_arg(args,uint64_t));
        } else putchar(*fmt);
    }
    va_end(args);
}
#include "../kernel/src/arch/x86_64/pro121_tick.inc"

int main(void) {
    pro121_tick_open();
    assert(!tick_audit.active);
    ready=true;
    pro121_tick_open();
    assert(tick_audit.active);
    for(unsigned n=0;n<1600;n++) {
        ticks++;
        uint64_t entry=(1+ticks*10000)*2700+(n==100?2700:0);
        if(n==100) {
            windows.active=WIN_COPY;
            windows.start=entry-30000;
            budget_point(entry-10000);
            windows.checkpoints=windows.pending.checkpoints=1;
            record_caller(123);
            windows.pending.caller=windows.pending.resume=123;
            assert(window_finish_at(entry-1000,true)==WIN_COPY);
            window_event_at(WIN_YIELD,entry-1000);
            yield_record((struct yield_mark){entry-950,0,0,n},123,WIN_COPY,entry-550);
            window_event_at(WIN_RESUME,entry-500);
            jitter.pending.calls=1;
            jitter.pending.last=jitter.pending.completed=257+109;
            jitter.pending.call_start=entry-30000;
            jitter.pending.call_duration=29000;
            jitter_span(0,entry-4000,entry-2000);
            jitter_span(JITTER_BLIT,entry-6000,entry-1500);
        }
        if(n==101) {
            window_event_at(WIN_SLEEP,entry-150000);
            window_event_at(WIN_SWITCH,entry-130000);
            window_event_at(WIN_SWITCH,entry-120000);
            window_event_at(WIN_HALT,entry-100000);
            window_dispatch(32);
        }
        if(n==102) {
            window_event_at(WIN_RETURN,entry-80000);
            window_event_at(WIN_WAKE,entry-70000);
        }
        tick_record(entry,entry+(n==100?54000:27000));
    }
    pro121_tick_close();
    assert(!tick_audit.active && !tick_audit.invalid);
    windows.active=WIN_BLIT;
    jitter.epoch++;
    assert(window_finish_at(50000000000ULL,false)==WIN_BLIT && windows.dropped==1);
    window_event_at(WIN_HALT,50000000000ULL);
    window_dispatch(33);
    window_dispatch(32);
    assert(!windows.pending.from_halt);
    memset(&budget,0,sizeof budget);
    for(unsigned j=1;j<=18;j++)budget_point(10001+j*100);
    budget_finish(WIN_COPY,10001,11808,false);
    budget.pieces[0].previous=52;
    struct budget_result original=budget_simulate(4000,10000);
    assert(!original.cuts && original.peak==1807 && original.delay==1756);
    struct budget_result shorter=budget_simulate(250,10000);
    assert(shorter.cuts==6 && shorter.copy_peak==300 && shorter.delay==249);
    struct graphics_cost replay={0};
    graphics_replay(&replay,&budget.pieces[0],250,10000);
    assert(replay.extra==6 && replay.peak==300 && replay.delay==249);
    budget.pieces[0].yielded=true;
    memset(&replay,0,sizeof replay);
    graphics_replay(&replay,&budget.pieces[0],250,10000);
    assert(replay.extra==5 && replay.peak==307 && replay.existing==1);
    assert(!budget.invalid);
    costs.count=YIELD_CAP;
    yield_record((struct yield_mark){1,0,0,0},123,0,10);
    assert(costs.invalid && costs.count==YIELD_CAP);
    budget.used=BUDGET_POINTS;
    budget_point(50000);
    assert(budget.invalid);
    ticks+=2;
    tick_record(50000000000ULL,50000000001ULL);
    assert(tick_audit.invalid);
    tick_audit.count=TICK_CAP;
    tick_record(1,2);
    assert(tick_audit.overflow && tick_audit.count==TICK_CAP);
}
