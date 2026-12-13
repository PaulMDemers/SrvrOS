#include <srvros/intel_bdw_private_frame.h>
#include <srvros/intel_bdw_scanout_mapping.h>

#define CHUNK 16u
#define PAGE 4096u

static uint32_t pixel(unsigned x, unsigned y)
{
    return ((x & 255u) << 16) | ((y & 255u) << 8) | ((x / 128u) ^ (y / 8u));
}

struct progress {
    struct bdw_private_result *out;
    void *ctx;
    bool (*held)(void *);
};

static bool copied(void *opaque)
{
    struct progress *p = opaque;
    unsigned remaining = BDW_PRIVATE_PAGES - p->out->copied;
    p->out->copied += remaining < CHUNK ? remaining : CHUNK;
    return p->held(p->ctx);
}

bool intel_bdw_private_frame(struct bdw_private_result *out, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t))
{
    struct scanout_memory_layout layout;
    const uintptr_t src = (uintptr_t)stage, dst = (uintptr_t)destination;
    const uint64_t source_bytes = BDW_PRIVATE_PIXELS * sizeof(*stage);
    const uintptr_t report = (uintptr_t)out;
    if (!out || report > UINTPTR_MAX - sizeof(*out) ||
        !stage || !destination || src % 4 || dst % PAGE || bytes != BDW_PRIVATE_PAGES * PAGE ||
        src > UINTPTR_MAX - source_bytes || dst > UINTPTR_MAX - bytes ||
        (src < dst + bytes && dst < src + source_bytes) || !held || !flush ||
        (report < dst + bytes && dst < report + sizeof(*out)) ||
        (report < src + source_bytes && src < report + sizeof(*out)) ||
        out->copied || out->flushed || out->verified || out->digest ||
        !scanout_memory_layout(1440, 900, 6144, true, &layout) || layout.pages + 128 != BDW_PRIVATE_PAGES)
        return false;

    for (unsigned y = 0; y < 900; ++y) {
        if (!(y % 8) && !held(ctx)) return false;
        for (unsigned x = 0; x < 1440; ++x) stage[y * 1440 + x] = pixel(x, y);
    }
    struct progress progress = {out, ctx, held};
    if (!held(ctx) || !intel_bdw_scanout_copy_checked(&layout, destination, bytes, stage,
            source_bytes, 1440 * 4, copied, &progress) || out->copied != BDW_PRIVATE_PAGES)
        return false;

    while (out->flushed < BDW_PRIVATE_PAGES) {
        unsigned remaining = BDW_PRIVATE_PAGES - out->flushed;
        unsigned count = remaining < CHUNK ? remaining : CHUNK;
        if (!held(ctx) || !flush(ctx, (uint8_t *)destination + out->flushed * PAGE, count * PAGE))
            return false;
        out->flushed += count;
    }

    return intel_bdw_private_verify(out, destination, bytes, ctx, held);
}

bool intel_bdw_private_verify(struct bdw_private_result *out, const void *destination,
    uint64_t bytes, void *ctx, bool (*held)(void *))
{
    const uintptr_t dst = (uintptr_t)destination, report = (uintptr_t)out;
    if (!out || !held || !destination || dst % PAGE || bytes != BDW_PRIVATE_PAGES * PAGE ||
        dst > UINTPTR_MAX - bytes || report > UINTPTR_MAX - sizeof(*out) ||
        (report < dst + bytes && dst < report + sizeof(*out)) ||
        out->verified || out->digest) return false;
    /* Decode in physical page order independently of the row-copy loops.
     * Verify all padding, including the entire 128-page fetch tail. */
    const volatile uint32_t *words = destination;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned page = 0; page < BDW_PRIVATE_PAGES; ++page) {
        if (!(page % CHUNK) && !held(ctx)) return false;
        for (unsigned i = 0; i < PAGE / 4; ++i) {
            unsigned x = (page % 12) * 128 + i % 128;
            unsigned y = (page / 12) * 8 + i / 128;
            uint32_t word = *words++;
            if (word != (x < 1440 && y < 900 ? pixel(x, y) : 0)) return false;
            hash = (hash ^ word) * UINT64_C(1099511628211);
        }
        ++out->verified;
    }
    if (!held(ctx) || hash != UINT64_C(0xf71421456a483ba5)) return false;
    out->digest = hash;
    return true;
}
