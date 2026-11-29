#ifndef SRVROS_HASWELL_PRESENT_H
#define SRVROS_HASWELL_PRESENT_H

#include <stdint.h>

#define HSW_PRESENT_WIDTH 1366u
#define HSW_PRESENT_HEIGHT 768u
#define HSW_PRESENT_SPAN_WORDS 256u
#define HSW_PRESENT_COLUMNS 6u
#define HSW_PRESENT_SPAN_COUNT (HSW_PRESENT_HEIGHT * HSW_PRESENT_COLUMNS)
#define HSW_PRESENT_BATCH 96u
#define HSW_PRESENT_LIMIT_BYTES (HSW_PRESENT_BATCH * HSW_PRESENT_SPAN_WORDS * sizeof(uint32_t))

/* A span ID selects a single visible scanline segment in row-major order.
 * An upload returns the size of the committed prefix in spans. */
struct srv_hsw_present {
    uint64_t abi_version, struct_size;
    const uint32_t *canvas;
    uint64_t count;
    uint16_t spans[HSW_PRESENT_BATCH];
};

static inline unsigned hsw_present_x(unsigned span) {
    return span % HSW_PRESENT_COLUMNS * HSW_PRESENT_SPAN_WORDS;
}
static inline unsigned hsw_present_y(unsigned span) {
    return span / HSW_PRESENT_COLUMNS;
}
static inline unsigned hsw_present_words(unsigned span) {
    unsigned remaining = HSW_PRESENT_WIDTH - hsw_present_x(span);
    return remaining < HSW_PRESENT_SPAN_WORDS ? remaining : HSW_PRESENT_SPAN_WORDS;
}

#endif
