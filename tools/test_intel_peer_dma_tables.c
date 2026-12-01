#include <srvros/intel_peer_dma_tables.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PAGE = 4096, WORDS = PAGE / sizeof(uint64_t), PAGES = 64 };
static _Alignas(PAGE) uint64_t arena[PAGES * WORDS];
static const struct intel_peer_dma_layout layout = {
    .arena = arena,
    .arena_physical = 0x1000000,
    .arena_pages = PAGES,
    .scanout_begin = 0x4000000,
    .scanout_end = 0x45cc000,
};
static const struct intel_peer_dma_span spans[] = {
    {0x1ff000, 0x201000, 0x00a0, INTEL_PEER_DMA_READ},
    {0x280000, 0x281000, 0x00a8, INTEL_PEER_DMA_WRITE},
    {0x282000, 0x283000, 0x00a0, INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE},
    {0x3ffff000, 0x40001000, 0x0200, INTEL_PEER_DMA_READ},
    {0x7ffffff000ull, 0x8000000000ull, 0x0200, INTEL_PEER_DMA_READ},
};
enum { SPAN_COUNT = sizeof spans / sizeof spans[0] };

static const uint64_t *follow(uint64_t entry, size_t pages, unsigned expected_flags)
{
    assert((entry & 0xfff) == expected_flags);
    const uint64_t physical = entry & ~UINT64_C(0xfff);
    assert(physical >= layout.arena_physical + PAGE);
    const uint64_t offset = physical - layout.arena_physical;
    assert(offset < pages * PAGE);
    return arena + offset / sizeof(uint64_t);
}

static uint64_t lookup(unsigned requester, uint64_t address, unsigned domain, size_t pages)
{
    const size_t root = (requester >> 8) * 2;
    assert(arena[root + 1] == 0);
    if (!arena[root]) return 0;
    const uint64_t *table = follow(arena[root], pages, 1);
    const size_t entry = (requester & 255) * 2;
    if (!table[entry]) {
        assert(table[entry + 1] == 0);
        return 0;
    }
    assert(table[entry + 1] == ((domain << 8) | 2));
    table = follow(table[entry], pages, 1);
    const unsigned index[] = {address >> 39, (address >> 30) & 511, (address >> 21) & 511};
    for (size_t i = 0; i < sizeof index / sizeof index[0]; ++i) {
        const uint64_t entry = table[index[i]];
        if (!entry) return 0;
        table = follow(entry, pages, 3);
    }
    return table[(address >> 12) & 511];
}

static size_t test_tables(void)
{
    memset(arena, 0xff, sizeof arena);
    const size_t pages = intel_peer_dma_build(&layout, spans, SPAN_COUNT);
    assert(pages && pages < PAGES);
    static const unsigned domains[] = {1, 2, 1, 3, 3};
    for (size_t i = 0; i < SPAN_COUNT; ++i) {
        const struct intel_peer_dma_span *span = &spans[i];
        for (uint64_t a = span->begin; a < span->end; a += PAGE) {
            assert(lookup(span->requester, a, domains[i], pages) == (a | span->access));
            assert(!lookup(0x0010, a, 0, pages));
            assert(!lookup(0x0300, a, 0, pages));
            for (size_t j = 0; j < SPAN_COUNT; ++j) {
                if (spans[j].requester != span->requester)
                    assert(!lookup(spans[j].requester, a, domains[j], pages));
            }
        }
        assert(!lookup(span->requester, span->end, domains[i], pages));
        assert(!lookup(span->requester, layout.scanout_end - PAGE, domains[i], pages));
        assert(!lookup(span->requester, layout.arena_physical, domains[i], pages));
    }
    return pages;
}

static void test_refusals(size_t used)
{
    struct intel_peer_dma_layout small = layout;
    for (size_t capacity = 1; capacity < used; ++capacity) {
        memset(arena, 0xff, sizeof arena);
        small.arena_pages = capacity;
        assert(!intel_peer_dma_build(&small, spans, SPAN_COUNT));
        for (size_t i = 0; i < capacity * WORDS; ++i) assert(arena[i] == 0);
        assert(arena[capacity * WORDS] == UINT64_MAX);
    }

    const struct intel_peer_dma_span refused[] = {
        {0, PAGE, 0x00a0, 1},
        {0x100001, 0x101000, 0x00a0, 1},
        {0x100000, 0x101001, 0x00a0, 1},
        {0x100000, 0x100000, 0x00a0, 1},
        {0x100000, 0x101000, 0x0010, 1},
        {0x100000, 0x101000, 0x00a0, 0},
        {0x100000, 0x101000, 0x00a0, 5},
        {0x1000000, 0x1001000, 0x00a0, 1},
        {0x3fff000, 0x4001000, 0x00a0, 1},
        {0x45cb000, 0x45cd000, 0x00a0, 1},
        {0x8b7ff000, 0x8b801000, 0x00a0, 1},
        {0xbffff000, 0xc0001000, 0x00a0, 1},
        {0x7ffffff000ull, 0x8000001000ull, 0x00a0, 1},
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; ++i)
        assert(!intel_peer_dma_build(&layout, &refused[i], 1));

    struct intel_peer_dma_span overlap[] = {spans[0], spans[1]};
    overlap[1].begin = spans[0].end - PAGE;
    assert(!intel_peer_dma_build(&layout, overlap, 2));
    struct intel_peer_dma_layout invalid = layout;
    invalid.arena_physical = layout.scanout_end - PAGE;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
    invalid = layout;
    invalid.arena++;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
    invalid = layout;
    invalid.arena_pages = SIZE_MAX;
    assert(!intel_peer_dma_build(&invalid, spans, SPAN_COUNT));
}

int main(int argc, char **argv)
{
    memset(arena, 0xff, sizeof arena);
    assert(!intel_peer_dma_build(&layout, NULL, 1));
    assert(intel_peer_dma_build(&layout, NULL, 0) == 1);
    for (size_t i = 0; i < WORDS; ++i) assert(arena[i] == 0);
    assert(arena[WORDS] == UINT64_MAX);
    if (argc == 2 && strcmp(argv[1], "--qemu-deny-image") == 0)
        return fwrite(arena, PAGE, 1, stdout) == 1 ? 0 : 1;

    const size_t pages = test_tables();
    if (argc == 2 && strcmp(argv[1], "--qemu-image") == 0)
        return fwrite(arena, PAGE, pages, stdout) == pages ? 0 : 1;

    test_refusals(pages);
    puts("intel-peer-dma-tables: PASS requester domains, leaf permissions and reserved holes, arena exhaustion and physical bounds");
}
