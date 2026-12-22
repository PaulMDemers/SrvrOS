#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static char last[160];
static bool visible = true;
static bool home_held;
static bool scheduler_home_held(void) { return home_held; }
static void console_printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    /* The kernel consumes 64-bit integers with %u and %x. */
    if (strstr(fmt, "stage=")) {
        uint64_t stage = va_arg(args, uint64_t);
        uint64_t complete = va_arg(args, uint64_t);
        snprintf(last, sizeof last, fmt, (unsigned)stage, (unsigned)complete);
    }
    va_end(args);
}
static bool console_sync(void) {
    assert(!home_held);
    return visible;
}

/* Intentionally provide no port I/O or RTC hooks. */
#include "../kernel/src/arch/x86_64/air72_progress.inc"

int main(void) {
    assert(!air_trace_plan(false, 0));
    for (unsigned enabled = 1; enabled <= UINT16_MAX; enabled++)
        assert(!air_trace_plan(true, enabled));
    s3_air72_progress(1);
    assert(!air_trace.stage);
    for (unsigned fault = 0; fault <= 13; fault++) {
        memset(&air_trace, 0, sizeof air_trace);
        last[0] = 0;
        assert(air_trace_plan(true, 0));
        assert(!air_trace_plan(true, 0));
        for (unsigned stage = 1; stage <= 9; stage++) {
            if (stage == fault) continue;
            visible = !(fault == 10 && stage == 4);
            s3_air72_progress(stage);
            if (fault == 11) s3_air72_progress(stage);
            if (fault == 12) s3_air72_progress(10);
            if (fault == 13) break;
        }
        s3_air72_complete();
        assert(!air_trace.planned && !air_trace_plan(true, 0));
        assert(!strcmp(last, fault == 0 ? "air72-trace: stage=9 complete=1\n" :
            fault == 13 ? "air72-trace: stage=1 complete=0\n" :
            fault == 9 ? "air72-trace: stage=8 complete=0\n" : "air72-trace: stage=9 complete=0\n"));
    }
    /* While Home owns the panel, keep the trace without driving the console. */
    memset(&air_trace, 0, sizeof air_trace);
    home_held = true;
    visible = false;
    assert(air_trace_plan(true, 0));
    for (unsigned stage = 1; stage <= 9; stage++) s3_air72_progress(stage);
    s3_air72_complete();
    assert(!strcmp(last, "air72-trace: stage=9 complete=1\n"));
    puts("air72-trace: PASS Home ownership, OSYS drift, fixed enables, all nine omissions and display failure");
}
