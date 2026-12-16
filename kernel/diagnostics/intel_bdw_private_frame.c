#include <srvros/intel_bdw_private_frame.h>
#include <srvros/intel_bdw_scanout_mapping.h>

#define CHUNK 16u
#define PAGE 4096u

static uint32_t pixel(unsigned x, unsigned y)
{
    return ((x & 255u) << 16) | ((y & 255u) << 8) | ((x / 128u) ^ (y / 8u));
}

struct frame_mode {
    uint32_t width, height, stride, pages;
    uint64_t digest;
};
static const struct frame_mode air72 = {1440,900,6144,BDW_PRIVATE_PAGES,UINT64_C(0xf71421456a483ba5)};
static const struct frame_mode air71 = {1366,768,5632,BDW_AIR71_PRIVATE_PAGES,UINT64_C(0x838140d40161c1a5)};

struct progress {
    unsigned pages;
    struct bdw_private_result *out;
    void *ctx;
    bool (*held)(void *);
};

static bool copied(void *opaque)
{
    struct progress *p = opaque;
    unsigned remaining = p->pages - p->out->copied;
    p->out->copied += remaining < CHUNK ? remaining : CHUNK;
    return p->held(p->ctx);
}

static bool verify_frame(const struct frame_mode *mode, struct bdw_private_result *out, const void *destination,
    uint64_t bytes, void *ctx, bool (*held)(void *))
{
    const uintptr_t dst = (uintptr_t)destination, report = (uintptr_t)out;
    if (!out || !held || !destination || dst % PAGE || bytes != mode->pages * PAGE ||
        dst > UINTPTR_MAX - bytes || report > UINTPTR_MAX - sizeof(*out) ||
        (report < dst + bytes && dst < report + sizeof(*out)) ||
        out->verified || out->digest) return false;
    /* Decode in physical page order independently of the row-copy loops.
     * Verify all padding, including the entire 128-page fetch tail. */
    const volatile uint32_t *words = destination;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned page = 0; page < mode->pages; ++page) {
        if (!(page % CHUNK) && !held(ctx)) return false;
        for (unsigned i = 0; i < PAGE / 4; ++i) {
            unsigned x = (page % (mode->stride / 512)) * 128 + i % 128;
            unsigned y = (page / (mode->stride / 512)) * 8 + i / 128;
            uint32_t word = *words++;
            if (word != (x < mode->width && y < mode->height ? pixel(x, y) : 0)) return false;
            hash = (hash ^ word) * UINT64_C(1099511628211);
        }
        ++out->verified;
    }
    if (!held(ctx) || hash != mode->digest) return false;
    out->digest = hash;
    return true;
}

static bool draw_frame(const struct frame_mode *mode, struct bdw_private_result *out, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t))
{
    struct scanout_memory_layout layout;
    const uintptr_t src = (uintptr_t)stage, dst = (uintptr_t)destination;
    const uint64_t source_bytes = ((uint64_t)mode->width * mode->height) * sizeof(*stage);
    const uintptr_t report = (uintptr_t)out;
    if (!out || report > UINTPTR_MAX - sizeof(*out) ||
        !stage || !destination || src % 4 || dst % PAGE || bytes != mode->pages * PAGE ||
        src > UINTPTR_MAX - source_bytes || dst > UINTPTR_MAX - bytes ||
        (src < dst + bytes && dst < src + source_bytes) || !held || !flush ||
        (report < dst + bytes && dst < report + sizeof(*out)) ||
        (report < src + source_bytes && src < report + sizeof(*out)) ||
        out->copied || out->flushed || out->verified || out->digest ||
        !scanout_memory_layout(mode->width, mode->height, mode->stride, true, &layout) || layout.pages + 128 != mode->pages)
        return false;

    for (unsigned y = 0; y < mode->height; ++y) {
        if (!(y % 8) && !held(ctx)) return false;
        for (unsigned x = 0; x < mode->width; ++x) stage[y * mode->width + x] = pixel(x, y);
    }
    struct progress progress = {mode->pages, out, ctx, held};
    if (!held(ctx) || !intel_bdw_scanout_copy_checked(&layout, destination, bytes, stage,
            source_bytes, mode->width * 4, copied, &progress) || out->copied != mode->pages)
        return false;

    while (out->flushed < mode->pages) {
        unsigned remaining = mode->pages - out->flushed;
        unsigned count = remaining < CHUNK ? remaining : CHUNK;
        if (!held(ctx) || !flush(ctx, (uint8_t *)destination + out->flushed * PAGE, count * PAGE))
            return false;
        out->flushed += count;
    }

    return verify_frame(mode, out, destination, bytes, ctx, held);
}

bool intel_bdw_private_frame(struct bdw_private_result *out, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t))
{
    return draw_frame(&air72, out, stage, destination, bytes, ctx, held, flush);
}

bool intel_bdw_private_verify(struct bdw_private_result *out, const void *destination,
    uint64_t bytes, void *ctx, bool (*held)(void *))
{
    return verify_frame(&air72, out, destination, bytes, ctx, held);
}

bool intel_bdw_air71_private_frame(struct bdw_private_result *out, uint32_t *stage,
    void *destination, uint64_t bytes, void *ctx, bool (*held)(void *),
    bool (*flush)(void *, void *, uint32_t))
{
    return draw_frame(&air71, out, stage, destination, bytes, ctx, held, flush);
}

bool intel_bdw_air71_private_verify(struct bdw_private_result *out, const void *destination,
    uint64_t bytes, void *ctx, bool (*held)(void *))
{
    return verify_frame(&air71, out, destination, bytes, ctx, held);
}
