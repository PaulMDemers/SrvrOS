#ifndef SRVROS_WAYLAND_BUFFER_H
#define SRVROS_WAYLAND_BUFFER_H

#include <stdint.h>
#include <wayland-server-protocol.h>

/* Pending surface damage is double buffered. Clip in 64 bits before
 * unioning client rectangles. Empty means use the conservative full copy. */
struct buffer_damage {
    uint32_t left, top, right, bottom;
};

static inline void buffer_damage_add(struct buffer_damage *d, int32_t x, int32_t y,
                                     int32_t width, int32_t height) {
    int64_t right = (int64_t)x + width, bottom = (int64_t)y + height;
    if (width <= 0 || height <= 0 || right <= 0 || bottom <= 0) return;
    uint32_t left = x < 0 ? 0 : (uint32_t)x, top = y < 0 ? 0 : (uint32_t)y;
    if (!d->right || left < d->left) d->left = left;
    if (!d->bottom || top < d->top) d->top = top;
    if (right > d->right) d->right = (uint32_t)right;
    if (bottom > d->bottom) d->bottom = (uint32_t)bottom;
}

struct buffer_state {
    uint32_t scale, transform;
};

static inline int buffer_size(struct buffer_state state, uint32_t w, uint32_t h,
                              uint32_t *width, uint32_t *height) {
    if (!state.scale || w % state.scale || h % state.scale) return -1;
    int swap = state.transform & 1;
    *width = (swap ? h : w) / state.scale;
    *height = (swap ? w : h) / state.scale;
    return 0;
}

/* Convert a surface point back into the client's stored pixel grid.
 * The client flips about the vertical axis before counterclockwise rotation.
 * The caller has checked the logical bounds and divisibility by scale. */
static inline uint32_t buffer_offset(struct buffer_state state, uint32_t w, uint32_t h,
                                     uint32_t x, uint32_t y) {
    x *= state.scale;
    y *= state.scale;
    if (state.transform & WL_OUTPUT_TRANSFORM_FLIPPED)
        x = ((state.transform & 1) ? h : w) - 1 - x;
    switch (state.transform & 3) {
    case WL_OUTPUT_TRANSFORM_90:  return (h - 1 - x) * w + y;
    case WL_OUTPUT_TRANSFORM_180: return (h - 1 - y) * w + w - 1 - x;
    case WL_OUTPUT_TRANSFORM_270: return x * w + w - 1 - y;
    default: return y * w + x;
    }
}

#endif
