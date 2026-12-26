#ifndef PRO121_Q35_COMPARE_H
#define PRO121_Q35_COMPARE_H
#include <stdbool.h>
#include <stdint.h>

#define Q35_UNIT 0xfed90000ull
#define Q35_IRTA 0x8afa7007ull
#define Q35_TAG 0x3130545631323150ull
#define RECEIPT_OFFSET 2048u
struct sample { uint64_t status, version, cap, ecap, root, irta; };
struct observation {
    uint64_t tag, boot, unit, passes;
    struct sample before;
    uint64_t check;
};
_Static_assert(sizeof(struct observation) == 88, "Q35 VT-d receipt");

static inline uint64_t checksum(const struct observation *r)
{
    uint64_t value = 14695981039346656037ull;
    const struct sample *s = &r->before;
    const uint64_t words[] = {r->tag, r->boot, r->unit, r->passes, s->status,
                              s->version, s->cap, s->ecap, s->root, s->irta};
    for (unsigned i = 0; i < 10; ++i) value = (value ^ words[i]) * 1099511628211ull;
    return value;
}

static inline bool valid(const struct observation *r, uint64_t boot, uint64_t root)
{
    const struct sample *s = &r->before;
    return r->tag == Q35_TAG && boot && r->boot == boot && r->unit == Q35_UNIT && r->passes == 2 &&
           r->check == checksum(r) && root && s->root == root && s->irta == Q35_IRTA &&
           s->version && s->version < UINT32_MAX && s->cap && (s->ecap & 8) &&
           (s->status == 0xc3000000 || s->status == 0xc1000000 || s->status == 0x41000000);
}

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

// Report even an unexpected status transition. Never grant DMA authority.
static inline bool compare(read_fn read, void *ctx, const struct sample *before, struct sample *after)
{
    struct sample other;
    return sample_once(read, ctx, after) && sample_once(read, ctx, &other) &&
           same_unit_and_pointers(after, &other) && after->status == other.status &&
           same_unit_and_pointers(before, after);
}
#endif
