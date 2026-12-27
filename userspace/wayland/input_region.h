#pragma once

#include <stdint.h>

/* Keep an ordered, bounded history. The last operation covering a point
 * determines membership, including holes and later additions. */
#define MAX_REGION_RECTS 64
struct input_rect { int32_t x, y, w, h; int add; };
struct input_shape {
    unsigned count;
    int full;
    struct input_rect rects[MAX_REGION_RECTS];
};

static inline void shape_update(struct input_shape *shape, int32_t x, int32_t y,
                                int32_t w, int32_t h, int add) {
    /* Only reject excess complexity if the region is used for input.
     * Arbitrary opaque regions are still valid. */
    if (w <= 0 || h <= 0) return;
    if (shape->count >= MAX_REGION_RECTS) {
        shape->count = MAX_REGION_RECTS + 1;
        return;
    }
    shape->rects[shape->count++] = (struct input_rect){x, y, w, h, add};
}

static inline int shape_contains(const struct input_shape *shape, int64_t sx, int64_t sy) {
    if (shape->count > MAX_REGION_RECTS) return 0;
    for (unsigned i = shape->count; i; i--) {
        const struct input_rect *rect = &shape->rects[i - 1];
        if (sx >= rect->x && sy >= rect->y && sx - rect->x < rect->w && sy - rect->y < rect->h)
            return rect->add;
    }
    return shape->full;
}
