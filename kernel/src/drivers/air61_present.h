#pragma once
#include "air61_tiles.h"

/* Fixed Air6,1 CPU-side state for a display_present backend. No register
 * access or ownership acquisition. The provider must validate its pinned
 * mapping, live surface and exclusion before admitting each CPU write.
 * A publish succeeds only after flush and verified latch. Never reuse an
 * uncertain image or silently fall back to the inherited framebuffer. */
enum air61_image { AIR61_A, AIR61_B, AIR61_INHERITED };
struct air61_pair {
    struct air61_tiles tiles;
    enum air61_image front;
    bool active, failed;
};
struct air61_provider {
    uint32_t *(*inactive)(enum air61_image front, enum air61_image back);
    bool (*present)(enum air61_image from, enum air61_image to);
};

static inline bool air61_pair_begin(struct air61_pair *p) {
    if (!p || p->active || p->failed) return false;
    *p = (struct air61_pair){.front=AIR61_INHERITED, .active=true};
    return air61_damage(&p->tiles,0,0,AIR_WIDTH,AIR_HEIGHT);
}

static inline bool air61_pair_frame(struct air61_pair *p, const struct air61_provider *io,
                                    const void *pixels, uint64_t pitch) {
    if (!p || !p->active || p->failed) return false;
    enum air61_image back = p->front==AIR61_A ? AIR61_B : AIR61_A;
    if (!pixels || pitch!=AIR_WIDTH*4 || !io || !io->inactive || !io->present) goto fail;
    uint32_t *dst = io->inactive(p->front,back);
    if (!dst || air61_pack(&p->tiles,back,dst,AIR_PADDED,pixels,AIR_PIXELS)<0 ||
        !io->present(p->front,back)) goto fail;
    p->front=back;
    return true;
fail:
    p->failed=true;
    return false;
}

static inline bool air61_pair_end(struct air61_pair *p,const struct air61_provider *io) {
    if (!p || !p->active || p->failed) return false;
    if (p->front!=AIR61_INHERITED &&
        (!io || !io->present || !io->present(p->front,AIR61_INHERITED))) {
        p->failed=true;
        return false;
    }
    p->front=AIR61_INHERITED;
    p->active=false;
    return true;
}
