/* Disposable Q35 guest only. Firmware allocation classes, no VT-d device. */
#include "common.h"

enum { mailbox = 0x18000000, pages = 301, ir = 296 };
static uint64_t where[pages];

static uint64_t kind(struct limine_memmap_response *map, uint64_t address)
{
    uint64_t end = 0, result = UINT64_MAX;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        struct limine_memmap_entry *e = map->entries[i];
        if (!e || e->base < end || !e->length || e->length > UINT64_MAX - e->base)
            finish("bad map\n");
        end = e->base + e->length;
        if (address >= e->base && address + 4096 <= end) result = e->type;
    }
    return result;
}

static void check(volatile uint8_t *gate, unsigned phase)
{
    if (*gate != phase - 1) finish("wrong gate\n");
    say("kernel: check firmware RAM\n");
    while (*gate == phase - 1) __asm__ volatile("pause" ::: "memory");
    if (*gate != phase) finish("wrong phase\n");
}

void kmain(void)
{
    __asm__ volatile("cli");
    struct limine_memmap_response *map = memmap_request.response;
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) ||
        LIMINE_LOADED_BASE_REVISION(limine_base_revision) != 6 ||
        !hhdm_request.response || !map || map->revision || !map->entries ||
        map->entry_count > 2048 || kind(map, mailbox) != LIMINE_MEMMAP_ACPI_NVS)
        finish("unsupported guest\n");
    uint64_t offset = hhdm_request.response->offset;
    volatile uint64_t *slots = (volatile uint64_t *)(offset + mailbox);
    volatile uint8_t *types = (volatile uint8_t *)(slots + pages);
    volatile uint8_t *gate = types + pages;

    for (unsigned i = 0; i < pages; i++) {
        uint64_t pa = slots[i];
        if (!pa || (pa & 4095) || pa >= (1ull << 30) || pa == mailbox)
            finish("bad guest range\n");
        for (unsigned j = 0; j < i; j++) if (where[j] == pa) finish("duplicate\n");
        where[i] = pa;
        uint64_t t = kind(map, pa);
        if (i == 0 || i == ir) {
            if (t != LIMINE_MEMMAP_RESERVED) finish("lost endpoint\n");
        } else if (t != LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE) {
            finish("unexpected child type\n");
        }
        types[i] = t;
    }
    check(gate, 1);
    pmm_init(map, offset);
    for (unsigned i = 0; i < pages; i++)
        if (!pmm_frame_has_tag(where[i], PMM_FRAME_RESERVED)) finish("unreserved frame\n");
    check(gate, 2);
    // Try every original base as an allocator lower bound. Leave a marker
    // in each returned page only after excluding the entire synthetic set.
    for (unsigned i = 0; i < pages; i++) {
        uint64_t pa = pmm_alloc_frames_above(1, where[i]);
        if (pa < where[i] || pa == mailbox) finish("unexpected allocation\n");
        for (unsigned j = 0; j < pages; j++)
            if (pa == where[j]) finish("table reused\n");
        *(volatile uint8_t *)(offset + pa) = 0xff;
    }
    for (unsigned i = 0; i < pages; i++)
        if (!pmm_frame_has_tag(where[i], PMM_FRAME_RESERVED)) finish("tag lost\n");
    check(gate, 3);
    finish("kernel: firmware allocation replay complete grants=0\n");
}
