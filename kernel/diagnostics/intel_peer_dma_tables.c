#include <srvros/intel_display_hda.h>
#include <srvros/intel_bdw_render.h>
#include <srvros/intel_dma_observe.h>
#include <srvros/air_gpu_boot.h>
#include <srvros/intel_peer_dma_tables.h>

#define PAGE_SIZE 4096u
#define PAGE_WORDS 512u
#define MAX_TABLE_PAGES 256u
#define ADDRESS_LIMIT (1ull << 39)
#define PTE_ADDRESS ((ADDRESS_LIMIT - 1) & ~(uint64_t)(PAGE_SIZE - 1))
#define GRAPHICS_REQUESTER 0x0010u
#define BAR2_BEGIN 0xb0000000ull
#define BAR2_END   0xc0000000ull
#define BAR0_BEGIN 0xc0000000ull
#define BAR0_END   0xc1000000ull
#define INTERRUPT_BEGIN 0xfee00000ull
#define INTERRUPT_END   0xfef00000ull
#define ROOT_PRESENT 1u
#define PAGE_ACCESS (INTEL_PEER_DMA_READ | INTEL_PEER_DMA_WRITE)
#define LARGE_PAGE (1u << 7)
#define CONTEXT_AW_48 2u
#define CONTEXT_DOMAIN_SHIFT 8u

struct table_builder {
    const struct intel_peer_dma_layout *layout;
    size_t used;
    unsigned domains;
};

struct physical_range {
    uint64_t begin, end;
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

static bool identity_leaves(struct table_builder *builder, uint64_t *table,
                            uint64_t first, unsigned shift, const struct physical_range *holes,
                            size_t hole_count)
{
    const uint64_t bytes = UINT64_C(1) << shift;
    for (unsigned index = 0; index < PAGE_WORDS; ++index) {
        const uint64_t begin = first + index * bytes, end = begin + bytes;
        bool intersects = false, excluded = false;
        for (size_t hole = 0; hole < hole_count; ++hole) {
            intersects |= overlap(begin, end, holes[hole].begin, holes[hole].end);
            excluded |= begin >= holes[hole].begin && end <= holes[hole].end;
        }
        if (excluded) continue;
        if (!intersects) {
            table[index] = begin | PAGE_ACCESS | (shift > 12 ? LARGE_PAGE : 0u);
            continue;
        }
        if (shift == 12) return false;
        uint64_t *next = table_child(builder, &table[index], PAGE_ACCESS);
        if (!next || !identity_leaves(builder, next, begin, shift - 9, holes, hole_count)) return false;
    }
    return true;
}

enum identity_policy {IDENTITY_PLAIN, IDENTITY_DISPLAY_BARS, IDENTITY_AIR_BOOT, IDENTITY_AIR_PROXY, IDENTITY_AIR_MAILBOX};

static size_t build_identity(const struct intel_peer_dma_layout *layout,
                             uint64_t private_begin, uint64_t private_end, enum identity_policy policy, uint64_t firmware, uint64_t interrupt, unsigned tail)
{
    if (!layout || !layout->arena || (uintptr_t)layout->arena % PAGE_SIZE ||
        !layout->arena_pages || layout->arena_pages > MAX_TABLE_PAGES ||
        layout->arena_physical >= ADDRESS_LIMIT) return 0;

    const uint64_t arena_end = layout->arena_physical + (layout->arena_pages + tail) * PAGE_SIZE;
    if (!allowed_physical_range(layout->arena_physical, arena_end) ||
        !allowed_physical_range(private_begin, private_end) ||
        !layout->scanout_begin || layout->scanout_begin >= layout->scanout_end ||
        layout->scanout_end > ADDRESS_LIMIT || (layout->scanout_begin | layout->scanout_end) % PAGE_SIZE ||
        overlap(layout->arena_physical, arena_end, private_begin, private_end) ||
        overlap(layout->arena_physical, arena_end, layout->scanout_begin, layout->scanout_end) ||
        overlap(private_begin, private_end, layout->scanout_begin, layout->scanout_end) ||
        overlap(layout->arena_physical, arena_end, INTERRUPT_BEGIN, INTERRUPT_END) ||
        overlap(private_begin, private_end, INTERRUPT_BEGIN, INTERRUPT_END) ||
        (policy != IDENTITY_PLAIN &&
         (overlap(layout->arena_physical, arena_end, BAR0_BEGIN, BAR0_END) ||
          overlap(private_begin, private_end, BAR0_BEGIN, BAR0_END) ||
          overlap(layout->scanout_begin, layout->scanout_end, BAR2_BEGIN, BAR0_END)))) return 0;

    if (policy >= IDENTITY_AIR_PROXY &&
        (overlap(layout->arena_physical, arena_end, INTEL_HDA_BASE, INTEL_HDA_BASE + 0x4000) ||
         overlap(private_begin, private_end, INTEL_HDA_BASE, INTEL_HDA_BASE + 0x4000))) return 0;
    const struct physical_range holes[] = {
        {layout->arena_physical, arena_end}, {private_begin, private_end}, {INTERRUPT_BEGIN, INTERRUPT_END},
        {BAR2_BEGIN, BAR0_END}, {INTEL_DMA_RMRR_BEGIN, INTEL_DMA_RMRR_END},
        {INTEL_HDA_BASE, INTEL_HDA_BASE + 0x4000},
        {AIR_OPREGION_START, AIR_OPREGION_START + AIR_OPREGION_PAGES * PAGE_SIZE},
        {0xfed1d000, 0xfed1e000}, /* PCH trap configuration */
        {0xfed90000, 0xfed92000}, /* Graphics and peer VT-d register pages */
        {firmware, firmware + PAGE_SIZE}, {interrupt, interrupt + PAGE_SIZE},
    };
    const size_t hole_count = policy == IDENTITY_AIR_MAILBOX ?
        sizeof holes / sizeof holes[0] - (firmware ? 0 : 2) : 3 + (size_t)policy;
    if (policy == IDENTITY_AIR_MAILBOX)
        for (size_t i = 6; i < hole_count; ++i)
            if (overlap(layout->arena_physical, arena_end, holes[i].begin, holes[i].end) ||
                overlap(private_begin, private_end, holes[i].begin, holes[i].end)) return 0;
    struct table_builder builder = {.layout = layout};
    uint64_t root_phys, context_phys, bus_zero_phys, pml4_phys;
    uint64_t *root = new_page(&builder, &root_phys);
    uint64_t *context = new_page(&builder, &context_phys);
    uint64_t *bus_zero = new_page(&builder, &bus_zero_phys);
    uint64_t *pml4 = new_page(&builder, &pml4_phys);
    if (!context || !bus_zero || !pml4) goto fail;
    uint64_t *pdpt = table_child(&builder, &pml4[0], PAGE_ACCESS);
    if (!pdpt || !identity_leaves(&builder, pdpt, 0, 30, holes, hole_count)) goto fail;

    for (unsigned devfn = 0; devfn < 256; ++devfn) {
        context[2 * devfn] = pml4_phys | ROOT_PRESENT;
        context[2 * devfn + 1] = (1u << CONTEXT_DOMAIN_SHIFT) | CONTEXT_AW_48;
        if (devfn != GRAPHICS_REQUESTER) {
            bus_zero[2 * devfn] = context[2 * devfn];
            bus_zero[2 * devfn + 1] = context[2 * devfn + 1];
        }
    }
    root[0] = bus_zero_phys | ROOT_PRESENT;
    for (unsigned bus = 1; bus < 256; ++bus)
        root[2 * bus] = context_phys | ROOT_PRESENT;
    return builder.used;

fail:
    clear_words(layout->arena, builder.used * PAGE_WORDS);
    return 0;
}

size_t intel_peer_dma_build_identity(const struct intel_peer_dma_layout *layout,
                                     uint64_t private_begin, uint64_t private_end)
{
    return build_identity(layout, private_begin, private_end, IDENTITY_PLAIN, 0, 0, 0);
}

size_t intel_peer_dma_build_display_identity(const struct intel_peer_dma_layout *layout,
                                             uint64_t private_begin, uint64_t private_end)
{
    return build_identity(layout, private_begin, private_end, IDENTITY_DISPLAY_BARS, 0, 0, 0);
}

size_t intel_peer_dma_build_air_boot_identity(const struct intel_peer_dma_layout *layout,
                                              uint64_t private_begin, uint64_t private_end)
{
    if (!layout || layout->scanout_begin != 0x8c001000ull ||
        layout->scanout_end != layout->scanout_begin + AIR_BOOT_SCANOUT_PAGES * PAGE_SIZE)
        return 0;
    return build_identity(layout, private_begin, private_end, IDENTITY_AIR_BOOT, 0, 0, 0);
}

size_t intel_peer_dma_build_air_proxy_identity(const struct intel_peer_dma_layout *layout,
                                              uint64_t private_begin, uint64_t private_end)
{
    if (!layout || private_end - private_begin != AIR_BOOT_SCANOUT_PAGES * PAGE_SIZE || layout->scanout_begin != 0x8c001000ull ||
        layout->scanout_end != layout->scanout_begin + AIR_BOOT_SCANOUT_PAGES * PAGE_SIZE)
        return 0;
    return build_identity(layout, private_begin, private_end, IDENTITY_AIR_PROXY, 0, 0, 0);
}

size_t intel_peer_dma_build_air_mailbox_identity(const struct intel_peer_dma_layout *layout,
                                              uint64_t private_begin, uint64_t private_end)
{
    if (!layout || private_end - private_begin != AIR_BOOT_SCANOUT_PAGES * PAGE_SIZE || layout->scanout_begin != 0x8c001000ull ||
        layout->scanout_end != layout->scanout_begin + AIR_BOOT_SCANOUT_PAGES * PAGE_SIZE)
        return 0;
    return build_identity(layout, private_begin, private_end, IDENTITY_AIR_MAILBOX, 0, 0, 0);
}

size_t intel_peer_dma_build_air_render_identity(const struct intel_peer_dma_layout *layout,
                                                uint64_t begin, uint64_t end)
{
    if (!layout || end <= begin || end - begin != AIR_BOOT_SCANOUT_PAGES*PAGE_SIZE + BDW_RENDER_BYTES ||
        layout->scanout_begin != 0x8c001000ull ||
        layout->scanout_end != layout->scanout_begin + AIR_BOOT_SCANOUT_PAGES*PAGE_SIZE) return 0;
    return build_identity(layout,begin,end,IDENTITY_AIR_MAILBOX, 0, 0, 0);
}

/* Validate the actual tree, including unused entries. Never follow an
 * unchecked physical link. Child pages are allocated in depth-first order. */
struct air_walk {
    const volatile uint64_t *arena;
    uint64_t base, image, image_end, arena_end;
    size_t next, used;
    uint64_t firmware, interrupt;
};

static bool air_level(struct air_walk *w, uint64_t start, unsigned shift)
{
    if (w->next >= w->used) return false;
    const volatile uint64_t *page = w->arena + w->next++ * PAGE_WORDS;
    const struct physical_range deny[] = {
        {w->base, w->arena_end},
        {w->image, w->image_end},
        {0x8ad03000, 0x8ad06000}, {0x8b800000, 0x90000000},
        {0xb0000000, 0xc1000000}, {0xc1610000, 0xc1614000},
        {0xfed1d000, 0xfed1e000}, {0xfed90000, 0xfed92000},
        {0xfee00000, 0xfef00000},
        {w->firmware, w->firmware + PAGE_SIZE}, {w->interrupt, w->interrupt + PAGE_SIZE},
    };
    const size_t count = sizeof deny / sizeof deny[0] - (w->firmware ? 0 : 2);
    if (shift == 30) {
        for (size_t j = 2; j < count; ++j)
            for (unsigned k = 0; k < 2; ++k)
                if (overlap(deny[k].begin, deny[k].end, deny[j].begin, deny[j].end)) return false;
    }
    const uint64_t step = UINT64_C(1) << shift;
    for (unsigned i = 0; i < PAGE_WORDS; ++i) {
        const uint64_t first = start + i * step, last = first + step;
        bool blocked = false, split = false;
        for (size_t j = 0; j < count; ++j) {
            if (last <= deny[j].begin || first >= deny[j].end) continue;
            if (first >= deny[j].begin && last <= deny[j].end) blocked = true;
            else split = true;
        }
        const uint64_t entry = page[i];
        if (blocked) {
            if (entry) return false;
        } else if (split) {
            if (shift == 12 || entry != (w->base + w->next * PAGE_SIZE + 3) ||
                !air_level(w, first, shift - 9)) return false;
        } else if (entry != (first | (shift == 12 ? 3u : 0x83u))) return false;
    }
    return true;
}

static unsigned table_pages(unsigned tail)
{
    return tail ? AIR_SCANOUT_TABLE_PAGES : 16u;
}

static bool check_air_tree(const uint64_t *arena, uint64_t physical,
                           size_t used, uint64_t private_begin, unsigned pages,
                           uint64_t firmware, uint64_t interrupt, unsigned tail)
{
    const uint64_t end = physical + (table_pages(tail) + tail) * PAGE_SIZE;
    const uint64_t image_end = private_begin + (uint64_t)pages * PAGE_SIZE;
    if (!arena || (uintptr_t)arena % PAGE_SIZE || used < 5 || used > (firmware ? table_pages(tail) : 15u) ||
        (uintptr_t)arena > UINTPTR_MAX - table_pages(tail) * PAGE_SIZE ||
        end > UINT64_C(0x100000000) || image_end > UINT64_C(0x100000000) ||
        !allowed_physical_range(physical, end) || !allowed_physical_range(private_begin, image_end) ||
        overlap(physical, end, private_begin, image_end)) return false;
    struct air_walk w = {arena, physical, private_begin, image_end, end, 4, used, firmware, interrupt};
    const volatile uint64_t *root = w.arena, *other = root + PAGE_WORDS;
    const volatile uint64_t *zero = other + PAGE_WORDS, *top = zero + PAGE_WORDS;
    const uint64_t context = physical + 3 * PAGE_SIZE + 1;
    for (unsigned i = 0; i < 256; ++i) {
        unsigned k = 2 * i;
        if (root[k] != physical + (i ? 1 : 2) * PAGE_SIZE + 1 || root[k+1] ||
            other[k] != context || other[k+1] != 0x102 ||
            zero[k] != (i == 0x10 ? 0 : context) || zero[k+1] != (i == 0x10 ? 0 : 0x102))
            return false;
    }
    if (top[0] != physical + 4 * PAGE_SIZE + 3) return false;
    for (unsigned i = 1; i < PAGE_WORDS; ++i)
        if (top[i]) return false;
    return air_level(&w, 0, 30) && w.next == used;
}

bool intel_peer_dma_check_air_mailbox(const uint64_t *arena, uint64_t physical,
                                     size_t used, uint64_t private_begin)
{
    return check_air_tree(arena,physical,used,private_begin,AIR_BOOT_SCANOUT_PAGES, 0, 0, 0);
}

bool intel_peer_dma_check_air_render(const uint64_t *arena, uint64_t physical,
                                    size_t used, uint64_t private_begin)
{
    return check_air_tree(arena,physical,used,private_begin,AIR_BOOT_SCANOUT_PAGES+BDW_RENDER_BYTES/PAGE_SIZE, 0, 0, 0);
}

static bool seed_bounds(uint64_t physical, uint64_t ram,
                        uint64_t firmware, uint64_t interrupt, unsigned pages, unsigned tail)
{
    return intel_dma_ordinary_low_page(firmware) && intel_dma_ordinary_low_page(interrupt) &&
        firmware != interrupt && physical >= 0x100000 && physical <= INTEL_DMA_RMRR_BEGIN - (table_pages(tail) + tail) * PAGE_SIZE &&
        ram >= 0x100000 && ram <= INTEL_DMA_RMRR_BEGIN - pages * PAGE_SIZE;
}

static size_t seed_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                        uint64_t firmware, uint64_t interrupt, unsigned pages, unsigned tail)
{
    if (!layout || layout->arena_pages != table_pages(tail) || !seed_bounds(layout->arena_physical, ram, firmware, interrupt, pages, tail) ||
        layout->scanout_begin != 0x8c001000ull ||
        layout->scanout_end != layout->scanout_begin + (tail ? tail : AIR_BOOT_SCANOUT_PAGES) * PAGE_SIZE)
        return 0;
    return build_identity(layout, ram, ram + pages * PAGE_SIZE, IDENTITY_AIR_MAILBOX, firmware, interrupt, tail);
}

static bool check_seed(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                        uint64_t firmware, uint64_t interrupt, unsigned pages, unsigned tail)
{
    return seed_bounds(physical, ram, firmware, interrupt, pages, tail) && check_air_tree(arena,physical,used,ram,pages,firmware,interrupt,tail);
}

_Static_assert(AIR_RENDER_FRAMES==BDW_RENDER_BYTES/PAGE_SIZE,"EFI render reservation");

size_t intel_peer_dma_build_air_seed_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return seed_identity(layout,ram,firmware,interrupt,AIR_BOOT_FRAMES,0);
}

bool intel_peer_dma_check_air_seed(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return check_seed(arena,physical,used,ram,firmware,interrupt,AIR_BOOT_FRAMES,0);
}

size_t intel_peer_dma_build_air_fresh_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return seed_identity(layout,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,0);
}

bool intel_peer_dma_check_air_fresh(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return check_seed(arena,physical,used,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,0);
}

/* Only the first AIR_SCANOUT_TABLE_PAGES are table storage. The adjacent scanout object
 * shares the exclusion, never the table allocator or its scrub loop. */
size_t intel_peer_dma_build_air_scanout_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return seed_identity(layout,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,AIR_BOOT_SCANOUT_PAGES);
}

bool intel_peer_dma_check_air_scanout(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return check_seed(arena,physical,used,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,AIR_BOOT_SCANOUT_PAGES);
}

size_t intel_peer_dma_build_air71_scanout_identity(const struct intel_peer_dma_layout *layout, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return seed_identity(layout,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,AIR71_OBSERVER_PAGES);
}

bool intel_peer_dma_check_air71_scanout(const uint64_t *arena, uint64_t physical, size_t used, uint64_t ram,
                                             uint64_t firmware, uint64_t interrupt)
{
    return check_seed(arena,physical,used,ram,firmware,interrupt,AIR_BOOT_FRAMES+AIR_RENDER_FRAMES,AIR71_OBSERVER_PAGES);
}
