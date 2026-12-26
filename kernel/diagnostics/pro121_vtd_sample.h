#ifndef PRO121_VTD_SAMPLE_H
#define PRO121_VTD_SAMPLE_H
#include <stdbool.h>
#include <stdint.h>

/* Read a fixed set of dwords. Register values never select addresses. */
struct sample { uint64_t status, version, cap, ecap, root, irta; };
static inline bool same_unit_and_pointers(const struct sample *a, const struct sample *b)
{
    return a->version == b->version && a->cap == b->cap && a->ecap == b->ecap &&
           a->root == b->root && a->irta == b->irta;
}

typedef uint32_t (*read_fn)(void *, unsigned);
static inline bool pair(read_fn read, void *ctx, unsigned offset, uint64_t *out)
{
    uint32_t hi = read(ctx, offset + 4);
    uint32_t lo = read(ctx, offset);
    if (hi == UINT32_MAX || lo == UINT32_MAX || read(ctx, offset + 4) != hi) return false;
    *out = ((uint64_t)hi << 32) | lo;
    return true;
}

static inline bool sample_once(read_fn read, void *ctx, struct sample *s)
{
    s->status = read(ctx, 28);
    s->version = read(ctx, 0);
    return s->status != UINT32_MAX && s->version != UINT32_MAX &&
           pair(read, ctx, 8, &s->cap) && pair(read, ctx, 16, &s->ecap) && (s->ecap & 8) &&
           pair(read, ctx, 32, &s->root) && pair(read, ctx, 184, &s->irta) &&
           s->status == read(ctx, 28);
}

#endif
