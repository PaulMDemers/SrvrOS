#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
            jitter.pending.calls=1;
            jitter.pending.last=jitter.pending.completed=257+109;
            jitter.pending.call_start=entry-30000;
            jitter.pending.call_duration=29000;
            jitter_span(0,entry-4000,entry-2000);
            jitter_span(JITTER_BLIT,entry-6000,entry-1500);
        }
        tick_record(entry,entry+(n==100?54000:27000));
    }
    pro121_tick_close();
    assert(!tick_audit.active && !tick_audit.invalid);
    ticks+=2;
    tick_record(50000000000ULL,50000000001ULL);
    assert(tick_audit.invalid);
    tick_audit.count=TICK_CAP;
    tick_record(1,2);
    assert(tick_audit.overflow && tick_audit.count==TICK_CAP);
}
