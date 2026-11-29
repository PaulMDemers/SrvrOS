#ifndef DESKD_HASWELL_PRESENT_H
#define DESKD_HASWELL_PRESENT_H

#include <stdbool.h>
#include <srvros/desk_render.h>
#include <srvros/haswell_present.h>
#include <srvros/key_event.h>

static inline bool hsw_present_visibility_key(uint64_t ready_us, const struct srv_key_event *key) {
    return ready_us && key->time_us > ready_us && key->flags == SRV_KEY_DOWN_EVENT &&
           !(key->modifiers & (SRV_KEY_CTRL | SRV_KEY_ALT | SRV_KEY_META)) &&
           (key->codepoint == 'v' || key->codepoint == 'V');
}

struct hsw_present_queue {
    uint8_t dirty[HSW_PRESENT_HEIGHT];
    unsigned pending, next;
};

/* The caller passes the compositor's already clipped damage rectangles. */
static inline void hsw_present_damage(struct hsw_present_queue *q, struct desk_rect r) {
    if (r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        r.x >= (int)HSW_PRESENT_WIDTH || r.y >= (int)HSW_PRESENT_HEIGHT ||
        r.w > (int)HSW_PRESENT_WIDTH - r.x || r.h > (int)HSW_PRESENT_HEIGHT - r.y)
        return;
    unsigned first = (unsigned)r.x / HSW_PRESENT_SPAN_WORDS;
    unsigned last = (unsigned)(r.x + r.w - 1) / HSW_PRESENT_SPAN_WORDS;
    for (int y = r.y; y < r.y + r.h; y++) {
        for (unsigned col = first; col <= last; col++) {
            unsigned mask = 1u << col;
            if (!(q->dirty[y] & mask)) q->pending++;
            q->dirty[y] |= mask;
        }
    }
}

static inline unsigned hsw_present_select(const struct hsw_present_queue *q,
                                           uint16_t spans[HSW_PRESENT_BATCH]) {
    unsigned count = 0, id = q->next;
    for (unsigned scanned = 0; scanned < HSW_PRESENT_SPAN_COUNT && count < HSW_PRESENT_BATCH && count < q->pending;
         scanned++, id = (id + 1) % HSW_PRESENT_SPAN_COUNT) {
        if (q->dirty[hsw_present_y(id)] & (1u << (id % HSW_PRESENT_COLUMNS))) spans[count++] = (uint16_t)id;
    }
    return count;
}

static inline uint64_t hsw_present_commit(struct hsw_present_queue *q, const uint16_t *spans, unsigned count) {
    uint64_t bytes = 0;
    for (unsigned i = 0; i < count; i++) {
        unsigned id = spans[i];
        q->dirty[hsw_present_y(id)] &= ~(1u << (id % HSW_PRESENT_COLUMNS));
        q->pending--;
        bytes += hsw_present_words(id) * sizeof(uint32_t);
        q->next = (id + 1) % HSW_PRESENT_SPAN_COUNT;
    }
    return bytes;
}

#endif
