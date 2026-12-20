#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t regs[16];
static uint16_t enabled;
static unsigned writes;
static bool drop;
static uint16_t inw(uint16_t port) { assert(port == 0x1802); return enabled; }
static uint8_t rtc_alarm_read(uint8_t index) {
    assert(index == 1 || index == 3 || index == 5 || index == 11);
    return regs[index];
}
static void rtc_alarm_write_second(uint8_t second) {
    assert(!enabled && regs[11] == 2);
    writes++;
    if (!drop) regs[1] = second;
}
static void console_printf(const char *fmt, ...) { (void)fmt; }
static void console_write(const char *msg) { (void)msg; }
static bool console_sync(void) { return true; }

#include "../kernel/src/arch/x86_64/s3_alarm.h"
#include "../kernel/src/arch/x86_64/air72_progress.inc"

static void reset(unsigned second) {
    memset(&air_trace, 0, sizeof air_trace);
    regs[1] = second;
    regs[3] = 0x59;
    regs[5] = 0x23;
    regs[11] = 2;
    enabled = writes = 0;
    drop = false;
}

int main(void) {
    for (unsigned original = 0; original < 256; original++) {
        reset(original);
        bool valid = original < 0x60 && original % 16 < 10;
        assert(air_trace_plan() == valid && !writes);
        if (!valid) continue;
        for (unsigned stage = 1; stage <= 9; stage++) {
            s3_air72_progress(stage);
            assert(writes == stage && regs[1] != original && rtc_bcd(regs[1], 0x59));
            assert(regs[1] == (air_trace.base | stage));
        }
        assert(s3_air72_complete() && writes == 10 && regs[1] == original);
        assert(!air_trace_plan());
    }
    for (unsigned fault = 0; fault < 7; fault++) {
        reset(0x12);
        assert(air_trace_plan());
        s3_air72_progress(1);
        switch (fault) {
        case 0: regs[1]++; break; /* Even another valid stage is foreign. */
        case 1: regs[3]--; break;
        case 2: regs[5]--; break;
        case 3: enabled = 0x400; break;
        case 4: regs[11] |= 0x20; break;
        case 5: regs[11] |= 0x80; break;
        case 6: regs[11] |= 4; break;
        }
        s3_air72_progress(2);
        assert(air_trace.failed && !s3_air72_complete() && writes == 1);
    }
    reset(0x22);
    enabled = 0x400;
    assert(!air_trace_plan() && !writes);
    reset(0x22);
    regs[11] |= 0x20;
    assert(!air_trace_plan() && !writes);
    reset(0x22);
    assert(air_trace_plan());
    drop = true;
    s3_air72_progress(1);
    assert(air_trace.failed && s3_air72_complete() && writes == 1);
    reset(0x22);
    assert(air_trace_plan());
    s3_air72_progress(1);
    s3_air72_progress(1);
    assert(air_trace.failed && writes == 1 && s3_air72_complete());
    puts("air72-trace: PASS all alarm seconds, nine stages, ownership drift, disabled-only admission and rollback");
}
