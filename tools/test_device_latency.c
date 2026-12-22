#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include "../kernel/diagnostics/device_latency.h"

void console_printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    for (; *fmt; ++fmt) {
        if (*fmt != '%') putchar(*fmt);
        else {
            ++fmt;
            assert(*fmt == 'u');
            printf("%llu", (unsigned long long)va_arg(args, uint64_t));
        }
    }
    va_end(args);
}
void console_write(const char *text) { fputs(text, stdout); }

int main(void) {
    struct latency_event events[7];
    struct latency_trace trace = {.events = events, .capacity = 7};
    latency_motion(&trace, 10, 12, 15, -5, 0);
    latency_motion(&trace, 11, 14, 15, 1, -1);
    latency_scan(&trace, 20, 2, -4, -1, true, true);
    latency_motion(&trace, 0, 31, 32, 1, 0);
    latency_frame(&trace, 24, 30, 40, 8);
    latency_scan(&trace, 42, 1, 1, 0, false, true);
    latency_frame(&trace, 44, 46, 50, 9);
    assert(!trace.overflow && trace.count == 7);
    latency_dump(&trace);
    latency_frame(&trace, 51, 52, 53, 10);
    assert(trace.overflow && trace.count == 7 && events[0].now == 15 && events[6].now == 50);
}
