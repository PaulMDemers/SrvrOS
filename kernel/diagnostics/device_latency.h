#pragma once
/* Opt-in, one serialized writer per trace. No clock reads, allocation,
 * controller service or printing in the input/presentation paths. */
#include <srvros/console.h>

struct latency_event {
    uint64_t kind, now, a, b, c, flags;
};

struct latency_trace {
    struct latency_event *events;
    size_t capacity, count;
    bool overflow;
};

static inline void latency_append(struct latency_trace *trace, struct latency_event event) {
    if (trace->count >= trace->capacity) {
        trace->overflow = true;
        return;
    }
    trace->events[trace->count++] = event;
}

static inline uint64_t latency_xy(int32_t x, int32_t y) {
    return ((uint64_t)(uint32_t)x << 32) | (uint32_t)y;
}

/* Record only successfully queued relative motion. Zero seen means unknown. */
static inline void latency_motion(struct latency_trace *trace, uint64_t seen,
        uint64_t dispatch, uint64_t enqueue, int32_t dx, int32_t dy) {
    latency_append(trace, (struct latency_event){
        1, enqueue, seen, dispatch, latency_xy(dx, dy), 0});
}

/* Preserve the number of constituent reports even if enqueue clocks tie.
 * moved refers to the resulting position after clipping to the desktop. */
static inline void latency_scan(struct latency_trace *trace, uint64_t now,
        uint64_t parts, int32_t dx, int32_t dy, bool held, bool moved) {
    latency_append(trace, (struct latency_event){
        2, now, parts, 0, latency_xy(dx, dy), (uint64_t)held | ((uint64_t)moved << 1)});
}

static inline void latency_frame(struct latency_trace *trace, uint64_t entry,
        uint64_t arm, uint64_t accepted, uint64_t sequence) {
    latency_append(trace, (struct latency_event){3, accepted, entry, arm, sequence, 0});
}

/* Call once after handback with recording stopped. SrvrOS %u consumes uint64_t. */
static inline void latency_dump(const struct latency_trace *trace) {
    console_printf("device-latency: v=1 rows=%u overflow=%u\n",
                   (uint64_t)trace->count, (uint64_t)trace->overflow);
    for (size_t i = 0; i < trace->count; ++i) {
        const struct latency_event *e = &trace->events[i];
        console_printf("dl1 %u %u %u %u %u %u\n",
                       e->kind, e->now, e->a, e->b, e->c, e->flags);
    }
    console_write("device-latency: end\n");
}
