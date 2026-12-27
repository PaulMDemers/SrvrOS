// Host fixture. All CPU table reads must stay within the four fake RAM pages.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define HOST_MODEL
#include "cpu_mapping.c"

static uint64_t memory[4][512];
static unsigned reads;
static const volatile uint64_t *ram(uint64_t p)
{
    assert(p >= 0x100000 && p < 0x104000 && p % PAGE == 0);
    reads++;
    return memory[(p - 0x100000) / PAGE];
}

static struct descriptor map[2];
static struct context ctx;
static struct walk start(unsigned level)
{
    memset(memory, 0, sizeof memory);
    reads = 0;
    ctx = (struct context){
        .root = 0x100000, .cr4 = 32, .efer = 0xc00, .large = true,
        .cache = {
            .cpu = {{0x756e6547,0x49656e69,0x6c65746e},0x306d4,0x11000,39,0x80010000},
            .status = CACHE_OBSERVED, .pat = 0x0007040600070406ull,
            .def_type = 0x806, .count = 1, .cap = 1,
            .base = {TARGET}, .mask = {((1ull << 39) - 4096) | 0x800}
        }
    };
    map[0] = (struct descriptor){4,0,0x100000,0,4,8};
    map[1] = map[0];
    for (unsigned l = 4; l >= level; l--) {
        unsigned shift = 12 + (l-1)*9;
        uint64_t base = TARGET & ~((1ull << shift)-1);
        memory[4-l][(TARGET >> shift) & 511] = l == level ?
            base | 7 | (l > 1 ? 128 : 0) : (0x101000 + (4-l)*PAGE) | 7;
    }
    return (struct walk){(void *)map, 1, sizeof(map[0]), &ctx, ram, 0, {0}};
}

int main(void)
{
    for (unsigned l=1; l<=3; ++l) {
        struct walk a = start(l);
        memory[0][0] = 0x101001 | NX;
        memory[4-l][(TARGET >> (12+9*(l-1))) & 511] |= (l == 1 ? 128 : PAGE);
        assert(!survey(&a) && reads == 5-l && a.r.direct.level == l && a.r.wp);
        assert(a.r.identity == 1 && a.r.aliases == 1 && !a.r.non_uc);
        assert(a.r.direct.index == 4 && !a.r.direct.mt && a.r.direct.pt == 6 && !a.r.direct.effective);
        assert(!a.r.direct.user && !a.r.direct.writable && !a.r.direct.executable && a.r.uc_slots == 0x88);
    }
    struct walk a = start(2), b = a;
    assert(!survey(&a));
    memory[0][0] |= 32;
    assert(!survey(&b) && equal(&a, &b));
    a = start(1); b = a;
    assert(!survey(&a));
    memory[0][0] &= ~2ull;
    assert(!survey(&b) && !equal(&a, &b));
    a = start(3);
    ctx.cache.mask[0] = 0;
    memory[1][4] = memory[1][3] | 24;
    assert(!survey(&a) && a.r.aliases == 2 && a.r.non_uc == 1 && a.r.direct.effective == 6);
    a = start(1);
    memory[0][0] = 0;
    assert(!survey(&a) && !a.r.aliases && !a.r.identity && reads == 1);
#define REFUSE(change, result, n) do { a = start(2); change; assert(survey(&a) == result && reads == n); } while (0)
    REFUSE(a.count = 2, BAD_MAP, 0);
    REFUSE(map[0].pages = UINT64_MAX, BAD_MAP, 0);
    REFUSE(map[0].type = 11, TABLE_TYPE, 0);
    REFUSE(map[0].attr |= 0x2000, TABLE_TYPE, 0);
    REFUSE(map[0].attr |= NX, TABLE_TYPE, 0);
    REFUSE(map[0].pages = 1, TABLE_ADDRESS, 1);
    REFUSE(ctx.root |= 1, BAD_CR3, 0);
    REFUSE(ctx.cr4 |= 4096, BAD_CPU, 0);
    REFUSE(ctx.cr4 |= (1u << 17), BAD_CPU, 0);
    REFUSE(ctx.cache.def_type = 0x800, TABLE_CACHE, 0);
    REFUSE(ctx.cache.pat = 3, CACHE, 0);
    REFUSE(memory[0][0] = TARGET | 1, TABLE_ADDRESS, 1);
    REFUSE(memory[0][0] |= 128, ENTRY, 1);
    REFUSE(memory[1][3] |= (1ull << 45), ENTRY, 2);
    REFUSE(memory[2][(TARGET >> 21)&511] |= 8192, MISALIGNED, 3);
    REFUSE(a.r.tables = TABLE_LIMIT, BUDGET, 0);
    puts("PASS CPU walk: three leaf sizes, PAT, permissions, aliases, drift, 16 refusals");
}
