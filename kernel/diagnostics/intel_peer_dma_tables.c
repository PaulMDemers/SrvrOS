#include <srvros/intel_dma_observe.h>
#include <srvros/intel_peer_dma_tables.h>

#define PAGE_SIZE 4096u
#define PAGE_WORDS 512u
#define MAX_TABLE_PAGES 256u
#define ADDRESS_LIMIT (1ull << 39)
#define PTE_ADDRESS ((ADDRESS_LIMIT - 1) & ~(uint64_t)(PAGE_SIZE - 1))
#define GRAPHICS_REQUESTER 0x0010u
#define BAR2_BEGIN 0xb0000000ull
#define BAR2_END   0xc0000000ull
#define ROOT_PRESENT 1u
#define PAGE_ACCESS (INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE)
#define CONTEXT_AW_48 2u
#define CONTEXT_DOMAIN_SHIFT 8u

struct table_builder {
    const struct intel_peer_dma_layout *layout;
    size_t used;
    unsigned domains;
};

static bool overlap(uint64_t begin, uint64_t end, uint64_t other_begin, uint64_t other_end)
{
    return begin < other_end && other_begin < end;
}

static bool allowed_physical_range(uint64_t begin, uint64_t end)
{
    return begin && begin < end && end <= ADDRESS_LIMIT &&
        !((begin | end) & (PAGE_SIZE - 1)) &&
        !overlap(begin, end, INTEL_DMA_RMRR_BEGIN, INTEL_DMA_RMRR_END) &&
        !overlap(begin, end, BAR2_BEGIN, BAR2_END);
}

static void clear_words(uint64_t *table, size_t words)
{
    for (size_t i = 0; i < words; ++i) table[i] = 0;
}

static uint64_t *new_page(struct table_builder *builder, uint64_t *physical)
{
    if (builder->used == builder->layout->arena_pages) return NULL;
    const size_t page = builder->used++;
    uint64_t *words = builder->layout->arena + page * PAGE_WORDS;
    *physical = builder->layout->arena_physical + page * PAGE_SIZE;
    clear_words(words, PAGE_WORDS);
    return words;
}

static uint64_t *table_child(struct table_builder *builder, uint64_t *entry, uint64_t flags)
{
    if (*entry) {
        const uint64_t physical = *entry & PTE_ADDRESS;
        return builder->layout->arena + (physical - builder->layout->arena_physical) / sizeof(uint64_t);
    }
    uint64_t physical;
    uint64_t *words = new_page(builder, &physical);
    if (words) *entry = physical | flags;
    return words;
}

static uint64_t *requester_table(struct table_builder *builder, uint64_t *root, uint16_t requester)
{
    uint64_t *context = table_child(builder, &root[2 * (requester >> 8)], ROOT_PRESENT);
    if (!context) return NULL;
    uint64_t *entry = &context[2 * (requester & 0xff)];
    if (!entry[0]) {
        /* Each domain consumes table pages, so the arena bounds this to 8 bits. */
        entry[1] = (++builder->domains << CONTEXT_DOMAIN_SHIFT) | CONTEXT_AW_48;
    }
    /* Legacy TT=00 allows only untranslated requests. */
    return table_child(builder, entry, ROOT_PRESENT);
}

static bool map_page(struct table_builder *builder, uint64_t *table, uint64_t address, uint8_t access)
{
    /* Indices for the four-level walk, using only 4 KiB leaves. */
    for (unsigned shift = 39; shift > 12; shift -= 9) {
        table = table_child(builder, &table[(address >> shift) & (PAGE_WORDS - 1)], PAGE_ACCESS);
        if (!table) return false;
    }
    table[(address >> 12) & (PAGE_WORDS - 1)] = address | access;
    return true;
}

size_t intel_peer_dma_build(const struct intel_peer_dma_layout *layout,
                            const struct intel_peer_dma_span *spans, size_t span_count)
{
    if (!layout || !layout->arena || (uintptr_t)layout->arena % PAGE_SIZE ||
        !layout->arena_pages || layout->arena_pages > MAX_TABLE_PAGES ||
        layout->arena_physical >= ADDRESS_LIMIT || (!spans && span_count)) return 0;

    const uint64_t arena_end = layout->arena_physical + layout->arena_pages * PAGE_SIZE;
    if (!allowed_physical_range(layout->arena_physical, arena_end) ||
        ((span_count || layout->scanout_begin || layout->scanout_end) &&
         (!allowed_physical_range(layout->scanout_begin, layout->scanout_end) ||
          overlap(layout->arena_physical, arena_end, layout->scanout_begin, layout->scanout_end)))) return 0;

    uint64_t previous_end = 0;
    for (size_t i = 0; i < span_count; ++i) {
        const struct intel_peer_dma_span *span = &spans[i];
        if (!allowed_physical_range(span->begin, span->end) || span->begin < previous_end ||
            span->requester == GRAPHICS_REQUESTER || !span->access || (span->access & ~PAGE_ACCESS) ||
            overlap(span->begin, span->end, layout->scanout_begin, layout->scanout_end) ||
            overlap(span->begin, span->end, layout->arena_physical, arena_end)) return 0;
        previous_end = span->end;
    }

    struct table_builder builder = {.layout = layout, .used = 1};
    uint64_t *root = layout->arena;
    clear_words(root, PAGE_WORDS);
    for (size_t i = 0; i < span_count; ++i) {
        const struct intel_peer_dma_span *span = &spans[i];
        uint64_t *table = requester_table(&builder, root, span->requester);
        if (table) {
            uint64_t address = span->begin;
            for (; address < span->end; address += PAGE_SIZE) {
                if (!map_page(&builder, table, address, span->access)) break;
            }
            if (address == span->end) continue;
        }
        clear_words(layout->arena, builder.used * PAGE_WORDS);
        return 0;
    }
    return builder.used;
}
