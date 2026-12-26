/* Host-only. Each process creates a fresh simulated boot with the real PMM.
 * The heap backing starts at the synthetic table arena, never at an SSD buffer.
 * No address from an observed root is used here. */
#if !__STDC_HOSTED__ || defined(NDEBUG)
#error Requires host assertions
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SRVROS_PMM_HOST_TEST
static uint64_t pmm_test_irq_save(void) { return 0; }
static void pmm_test_irq_restore(uint64_t flags) { assert(!flags); }
#include "../../kernel/src/memory/pmm.c"

void console_printf(const char *s, ...) { (void)s; }
void console_write(const char *s) { (void)s; }
void halt_forever(void) { abort(); }
void latency_enter(enum latency_site site) { assert(site == LATENCY_PMM); }
void latency_leave(enum latency_site site) { assert(site == LATENCY_PMM); }

enum { ARENA_BYTES = 256 * 4096 };
static _Alignas(4096) unsigned char ram[ARENA_BYTES + 4 * 1024 * 1024];
static unsigned char original[ARENA_BYTES];

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    const uint64_t base = 0x120000000ull, list = 0x74d03000, fis = 0x74d04000;
    size_t used = fread(ram, 1, ARENA_BYTES, stdin);
    assert(used && feof(stdin) && !ferror(stdin) && !(used % 4096) && used < ARENA_BYTES);
    memcpy(original, ram, ARENA_BYTES);

    struct limine_memmap_entry ssd = {list, 8192, LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE};
    struct limine_memmap_entry tables = {base, ARENA_BYTES, LIMINE_MEMMAP_ACPI_NVS};
    struct limine_memmap_entry free_ram = {base + ARENA_BYTES, sizeof ram - ARENA_BYTES,
                                          LIMINE_MEMMAP_USABLE};
    if (argc == 3) {
        /* Fresh boots with one child either reclaimable (current PMM) or
         * already usable (hypothetical reclaim). The two endpoints stay
         * reserved in both maps. Never edit the PMM bitmap directly. */
        char *end;
        unsigned long index = strtoul(argv[2], &end, 10);
        assert(!*end && index > 0 && index < used / 4096);
        bool reuse = !strcmp(argv[1], "child-usable");
        assert(reuse || !strcmp(argv[1], "child-reclaimable"));
        uint64_t offset = index * 4096;
        struct limine_memmap_entry left = {base, offset, LIMINE_MEMMAP_RESERVED};
        struct limine_memmap_entry child = {base + offset, 4096,
            reuse ? LIMINE_MEMMAP_USABLE : LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE};
        struct limine_memmap_entry right = {child.base + 4096, ARENA_BYTES - offset - 4096,
                                             LIMINE_MEMMAP_RESERVED};
        struct limine_memmap_entry *parts[] = {&ssd, &left, &child, &right, &free_ram};
        struct limine_memmap_response split = {.entry_count=5, .entries=parts};
        pmm_init(&split, (uintptr_t)ram - base);
        assert(pmm_pin_boot_dma(list, fis));
        assert(!memcmp(original, ram, ARENA_BYTES));
        assert(pmm_frame_has_tag(child.base, reuse ? PMM_FRAME_FREE : PMM_FRAME_RESERVED));
        uint64_t pa = pmm_alloc_frames_above(1, base);
        if (reuse) {
            assert(pa == child.base);
            memset(ram + offset, 0xa5, 4096);
            assert(memcmp(original + offset, ram + offset, 4096));
            assert(!memcmp(original, ram, offset));
            assert(!memcmp(original + offset + 4096, ram + offset + 4096, right.length));
        } else {
            assert(pa >= free_ram.base && !memcmp(original, ram, ARENA_BYTES));
        }
        assert(pmm_frame_has_tag(base, PMM_FRAME_RESERVED));
        assert(pmm_frame_has_tag(base + ARENA_BYTES - 4096, PMM_FRAME_RESERVED));
        assert(pmm_boot_dma_held(list, fis));
        return 0;
    }
    struct limine_memmap_entry *ranges[] = {&ssd, &tables, &free_ram};
    struct limine_memmap_response map = {.entry_count=3, .entries=ranges};
    const bool metadata = !strcmp(argv[1], "metadata");
    const bool gap = !strcmp(argv[1], "gap");
    if (metadata) {
        /* Mislabel the arena as part of the first usable run. */
        tables.type = LIMINE_MEMMAP_USABLE;
        tables.length = sizeof ram;
        map.entry_count = 2;
    } else if (gap) {
        /* Reserve the translation pages but omit the interrupt table. */
        tables.length -= 4096;
        free_ram.base -= 4096;
        free_ram.length += 4096;
    } else if (!strcmp(argv[1], "reclaimable")) {
        tables.type = LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE;
    } else {
        assert(!strcmp(argv[1], "held"));
    }

    pmm_init(&map, (uintptr_t)ram - base);
    assert(pmm_pin_boot_dma(list, fis));
    assert(pmm_boot_dma_held(list, fis));
    /* The root and interrupt page both still look reserved even if the PMM
     * metadata just overwrote them. Check backing independently of tags. */
    assert(pmm_frames_have_tag(base, 256, PMM_FRAME_RESERVED));
    assert((memcmp(original, ram, used) != 0) == metadata);
    assert((memcmp(original + ARENA_BYTES - 4096, ram + ARENA_BYTES - 4096, 4096) != 0)
           == (metadata || gap));
    assert(pmm_alloc_frames_above(1, base) >= base + ARENA_BYTES);
    assert(pmm_boot_dma_held(list, fis));
    return 0;
}
