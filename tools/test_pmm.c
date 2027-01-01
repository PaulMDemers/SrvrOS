#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
static bool irq_enabled = true;
static unsigned latency_depth, irq_saves;
static uint64_t pmm_test_irq_save(void) { ++irq_saves; bool f = irq_enabled; irq_enabled = false; return f; }
static void pmm_test_irq_restore(uint64_t f) { irq_enabled = f; }
#define SRVROS_PMM_HOST_TEST
#include "../kernel/src/memory/pmm.c"
void console_write(const char *s) { (void)s; }
void console_printf(const char *s, ...) { (void)s; }
static jmp_buf trap;
static bool expect_halt;
void halt_forever(void) {
    if (expect_halt) longjmp(trap, 1);
    abort();
}
void latency_enter(enum latency_site site) { assert(site == LATENCY_PMM); latency_depth++; }
void latency_leave(enum latency_site site) { assert(site == LATENCY_PMM && latency_depth); latency_depth--; }
#define FRAMES 32771 /* Exercise a partial final bitmap byte. */
static uint8_t bits[(FRAMES + 7) / 8];
static uint8_t reference[FRAMES];
static uint8_t tags[FRAMES];
static uint64_t naive_steps;
static uint32_t rng = 123;
static uint32_t random32(void) { rng = rng * 1664525 + 1013904223; return rng; }
static void reset(void) {
    bitmap = bits; frame_tags = tags; bitmap_bytes = sizeof(bits); frame_count = FRAMES;
    supply=(struct frame_supply){0};
    free_count = 0; search_steps = naive_steps = hint_steps = 0;
    memset(search_hints, 0, sizeof(search_hints));memset(run_hints,0,sizeof(run_hints));
    next_search_hint=next_run_hint=0;
    memset(bits, 0xff, sizeof(bits)); memset(reference, 1, sizeof(reference));
    memset(tag_counts, 0, sizeof(tag_counts));
    memset(frame_tags, PMM_FRAME_RESERVED, FRAMES);
    tag_counts[PMM_FRAME_RESERVED] = FRAMES;
    for (unsigned i = 256; i < FRAMES; i++) {
        bitmap_set(i, false); set_frame_tag(i, PMM_FRAME_FREE); reference[i] = 0;
    }
}
static uint64_t reference_alloc(unsigned count, uint64_t minimum) {
    unsigned run = 0;
    uint64_t start = (minimum + 4095) / 4096;
    for (uint64_t i = start; i < FRAMES; i++) {
        naive_steps++;
        run = reference[i] ? 0 : run + 1;
        if (run == count) {
            for (unsigned j = 0; j < count; j++) reference[i + 1 - count + j] = 1;
            return (i + 1 - count) * 4096;
        }
    }
    return 0;
}
static uint64_t alloc(unsigned n, uint64_t minimum) {
    uint64_t expected = reference_alloc(n, minimum);
    uint64_t got = pmm_alloc_frames_above_tagged(n, minimum, PMM_FRAME_GENERAL);
    assert(got == expected && irq_enabled && !latency_depth);
    return got;
}
static void release(uint64_t address, unsigned count) {
    pmm_free_frame_range(address, count);
    memset(reference + address / 4096, 0, count);
    uint8_t *p = pmm_phys_to_virt(address);
    for (unsigned i = 0; i < count * 4096; i++) assert(p[i] == PMM_POISON_FREE);
}
static void test_tag_range(void) {
    reset();
    uint64_t pa = pmm_alloc_frames_tagged(1504, PMM_FRAME_DMA);
    assert(pa);
    irq_saves = 0;
    assert(pmm_frames_have_tag(pa, 1504, PMM_FRAME_DMA) && irq_enabled && irq_saves == 1);
    const unsigned offsets[] = {0, 752, 1503};
    irq_enabled = false;
    for (unsigned i = 0; i < 3; ++i) {
        uint64_t frame = pa / PMM_FRAME_SIZE + offsets[i];
        tags[frame] = PMM_FRAME_GENERAL;
        assert(!pmm_frames_have_tag(pa, 1504, PMM_FRAME_DMA) && !irq_enabled);
        tags[frame] = PMM_FRAME_DMA;
        bitmap_set(frame, false);
        assert(!pmm_frames_have_tag(pa, 1504, PMM_FRAME_DMA) && !irq_enabled);
        bitmap_set(frame, true);
    }
    assert(pmm_frames_have_tag(pa, 1504, PMM_FRAME_DMA) && !irq_enabled);
    irq_enabled = true;
    assert(!pmm_frames_have_tag(pa, 0, PMM_FRAME_DMA));
    assert(!pmm_frames_have_tag(pa, UINT64_MAX, PMM_FRAME_DMA));
    assert(!pmm_frames_have_tag(pa + 1, 1, PMM_FRAME_DMA));
    assert(!pmm_frames_have_tag(pa, 1, (enum pmm_frame_tag)255));
    uint64_t last = (FRAMES - 1) * PMM_FRAME_SIZE;
    assert(!pmm_frames_have_tag(last, 2, PMM_FRAME_FREE));
    assert(pmm_frames_have_tag(last, 1, PMM_FRAME_FREE));
    assert(!pmm_frames_have_tag(last - 4096 * PMM_FRAME_SIZE, 4097, PMM_FRAME_FREE));
}

#ifdef SRVROS_PRO112_DISPLAY
#include "test_pro112_reserve.inc"
#endif

int main(void) {
#ifdef SRVROS_PRO112_DISPLAY
    test_display_reservation();
#endif
    test_tag_range();
    reset();
    assert(pmm_frame_has_tag(0,PMM_FRAME_RESERVED));
    assert(pmm_frame_has_tag(0x100000,PMM_FRAME_FREE));
    assert(!pmm_frame_has_tag(1,PMM_FRAME_RESERVED));
    assert(!pmm_frame_has_tag(FRAMES*4096ull,PMM_FRAME_RESERVED));
    assert(!pmm_frame_has_tag(0x100000,PMM_FRAME_PAGE_TABLE));
    assert(!pmm_frame_has_tag(0,(enum pmm_frame_tag)8));
    uint64_t tagged=pmm_alloc_frame_tagged(PMM_FRAME_PAGE_TABLE);
    assert(tagged && pmm_frame_has_tag(tagged,PMM_FRAME_PAGE_TABLE));
    bitmap_set(tagged/4096,false);assert(!pmm_frame_has_tag(tagged,PMM_FRAME_PAGE_TABLE));
    bitmap_set(tagged/4096,true);assert(pmm_frame_has_tag(tagged,PMM_FRAME_PAGE_TABLE));
    irq_enabled=false;assert(pmm_frame_has_tag(tagged,PMM_FRAME_PAGE_TABLE) && !irq_enabled);
    irq_enabled=true;
    struct limine_memmap_entry ram={.base=0x1000,.length=16*4096,.type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry kernel={.base=0x20000,.length=4*4096,.type=LIMINE_MEMMAP_EXECUTABLE_AND_MODULES};
    struct limine_memmap_entry acpi={.base=0x30000,.length=2*4096,.type=LIMINE_MEMMAP_ACPI_RECLAIMABLE};
    struct limine_memmap_entry fb={.base=0xfd000000,.length=16*1024*1024,.type=LIMINE_MEMMAP_FRAMEBUFFER};
    struct limine_memmap_entry hole={.base=0x40000,.length=0x100000,.type=LIMINE_MEMMAP_RESERVED};
    struct limine_memmap_entry *ranges[]={&ram,&kernel,&acpi,&fb,&hole};
    struct limine_memmap_response map={.entry_count=5,.entries=ranges};
    assert(count_ram_frames(&map)==22 && find_highest_managed_address(&map)==0xfe000000);
    ram.base++;ram.length-=2;assert(count_ram_frames(&map)==20);
    ram.base=UINT64_MAX-10;ram.length=100;assert(count_ram_frames(&map)==6);
    uint8_t *memory = malloc((size_t)FRAMES * 4096); assert(memory); hhdm = (uint64_t)memory;
    reset();
    struct frame_supply initial=pmm_supply();
    assert(initial.general==FRAMES-256 && initial.tables==FRAMES-8192 && initial.user==FRAMES-16384);
    uint64_t run=pmm_alloc_frames_above_tagged(4,PROCESS_USER_PAGE_MIN_PHYSICAL-8192,PMM_FRAME_HEAP);
    assert(run && pmm_supply().user==initial.user-2 && pmm_supply().tables==initial.tables-4);
    /* Reject a mixed range before poisoning or untagging its prefix. */
    uint64_t next=pmm_alloc_frames_above_tagged(1,run+4*PMM_FRAME_SIZE,PMM_FRAME_USER);
    assert(next==run+4*PMM_FRAME_SIZE);
    expect_halt=true;
    if (!setjmp(trap)) { pmm_return_heap_frames(run,5); abort(); }
    irq_restore(1);
    if (!setjmp(trap)) { pmm_free_frame(run); abort(); }
    irq_restore(1);
    expect_halt=false;
    assert(pmm_frames_have_tag(run,4,PMM_FRAME_HEAP) && !returned_heap);
    assert(pmm_supply().user==initial.user-3 && pmm_frame_has_tag(next,PMM_FRAME_USER));
    pmm_free_frame(next);
    pmm_return_heap_frames(run,4);
    assert(pmm_supply().user==initial.user && returned_heap==4 && !pmm_tagged_frames(PMM_FRAME_HEAP));
    const uint64_t floors[] = {0x4000000, 0x2000000, 0x100000};
    for (unsigned f = 0; f < 3; f++) {
        reset();
        for (unsigned i = 0; i < 8192; i++) assert(alloc(1, floors[f]));
        assert(search_steps <= 8192 && naive_steps > 30000000);
        printf("pmm-host: floor=%llu sequential bitmap steps=%llu reference=%llu\n",
               (unsigned long long)floors[f], (unsigned long long)search_steps,
               (unsigned long long)naive_steps);
    }
    release(256 * 4096, 1); assert(alloc(1, 0x100000) == 256 * 4096);
    /* A small hole must remain available after a larger request skips it. */
    release(258 * 4096, 1); assert(alloc(2, 0x100000));
    assert(alloc(1, 0x100000) == 258 * 4096);
    reset();
    for(unsigned i=257;i<FRAMES;i+=2) {
        bitmap_set(i,true);set_frame_tag(i,PMM_FRAME_GENERAL);reference[i]=1;
    }
    assert(!alloc(2,0x100000));uint64_t failed_scan=search_steps;
    for(unsigned i=0;i<64;i++)assert(!alloc(2,0x100000));
    assert(search_steps==failed_scan);
    printf("pmm-host: fragmented refusal initial=%llu repeated=64 additional=0\n",
        (unsigned long long)failed_scan);
    /* Free a bridge: a new valid run can start before the freed frame. */
    release(257*4096,1);assert(alloc(2,0x100000)==256*4096);
    assert(alloc(1,0x100000)==258*4096);
    reset();uint64_t requested=0;
    /* More sizes than run-cache slots must retain the shared dense frontier. */
    for(unsigned i=0;i<192;i++) { unsigned n=1+i%12;assert(alloc(n,0x100000));requested+=n; }
    assert(search_steps<=requested);
    reset();
    for(unsigned i=256;i<FRAMES-3;i++) {
        bitmap_set(i,true);set_frame_tag(i,PMM_FRAME_GENERAL);reference[i]=1;
    }
    assert(alloc(1,0x100000)==(FRAMES-3)*4096ull);
    assert(search_steps<=FRAMES/64+16);
    reset();uint64_t chunk=alloc(16,0x100000);assert(chunk);
    uint64_t before_hints=hint_steps;release(chunk,16);
    assert(hint_steps-before_hints<=PMM_SEARCH_HINTS);
    reset();
    for(unsigned i=256;i<FRAMES;i++) {
        bitmap_set(i,true);set_frame_tag(i,PMM_FRAME_GENERAL);reference[i]=1;
    }
    release(319*4096,2);assert(alloc(2,0x100000)==319*4096);
    reset();
    struct { uint64_t address; unsigned count; } slots[128] = {0};
    for (unsigned i = 0; i < 12000; i++) {
        unsigned slot = random32() % 128;
        if (slots[slot].address) {
            release(slots[slot].address, slots[slot].count); slots[slot].address = 0;
        } else {
            unsigned count = 1 + random32() % 64;
            uint64_t minimum = (random32() % 3) ? 0x100000 : (random32() % FRAMES) * 4096ull + 1;
            slots[slot].address = alloc(count, minimum); slots[slot].count = count;
        }
    }
    unsigned free_reference = 0;
    for (unsigned i = 0; i < FRAMES; i++) {
        assert(bitmap_get(i) == (bool)reference[i]); free_reference += !reference[i];
    }
    assert(free_reference == free_count && free_count == tag_counts[PMM_FRAME_FREE]);
    assert(!pmm_alloc_frames_above(1, UINT64_MAX));
    assert(!pmm_alloc_frames_above(1, FRAMES * 4096ull));
    assert(!pmm_alloc_frames_above(1, (FRAMES + 500) * 4096ull));
    assert(!pmm_alloc_frames_above(1, (FRAMES + 500) * 4096ull));
    assert(!pmm_alloc_frames(0)); assert(!pmm_alloc_frames(FRAMES + 1));
    irq_enabled = false; assert(pmm_alloc_frame() && !irq_enabled && !latency_depth);
    /* Exercise real metadata initialization and allocation above the old 8 GiB cap. */
    const uint64_t high_frame = 2 * 1024 * 1024;
    uint8_t *low_memory = malloc(4 * 1024 * 1024);
    uint8_t *high_page = malloc(4096);
    assert(low_memory && high_page);
    struct limine_memmap_entry low = {.base=0x100000, .length=4*1024*1024,
        .type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry high_ram = {.base=high_frame*4096, .length=4096,
        .type=LIMINE_MEMMAP_USABLE};
    struct limine_memmap_entry *high_ranges[] = {&low, &high_ram};
    struct limine_memmap_response high_map = {.entry_count=2, .entries=high_ranges};
    pmm_init(&high_map, (uint64_t)low_memory - low.base);
    assert(frame_count == high_frame + 1 && bitmap_get(low.base / 4096));
    assert(!bitmap_get(high_frame) && frame_tags[high_frame] == PMM_FRAME_FREE);
    uint64_t high = pmm_alloc_frames_above_tagged(1, high_frame * 4096, PMM_FRAME_USER);
    assert(high == high_frame * 4096 && pmm_tagged_frames(PMM_FRAME_USER) == 1);
    hhdm = (uint64_t)high_page - high;
    pmm_free_frame(high);
    assert(pmm_tagged_frames(PMM_FRAME_USER) == 0 && frame_tags[high_frame] == PMM_FRAME_FREE);
    /* Simulate an eventual bulk release around inherited DMA pages. */
    low.length = 0x100000;
    high_ram = (struct limine_memmap_entry){.base=0x200000, .length=6*4096,
        .type=LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE};
    pmm_init(&high_map, (uint64_t)low_memory - low.base);
    irq_enabled = true;
    const uint64_t a=0x202000, b=0x203000, before=free_count;
    memset(low_memory+0x100000, 0x59, high_ram.length);
    assert(!pmm_boot_dma_held(a,b) && !pmm_pin_boot_dma(0,b));
    assert(!pmm_pin_boot_dma(a,a) && !pmm_pin_boot_dma(a,b+1));
    assert(!pmm_pin_boot_dma(a,0x206000) && !pmm_pin_boot_dma(a,0x180000));
    assert(!boot_dma_intersects(a/4096,2));
    assert(pmm_pin_boot_dma(a,b) && pmm_pin_boot_dma(a,b));
    assert(!pmm_pin_boot_dma(b,a) && !pmm_pin_boot_dma(a,b+4096));
    assert(free_count==before && irq_enabled && !latency_depth);
    mark_range(high_ram.base, high_ram.length, false);
    assert(free_count==before+4 && pmm_boot_dma_held(a,b));
    assert(!pmm_alloc_frames_above(3,0x200000));
    assert(pmm_alloc_frames_above(2,0x200000)==0x200000);
    assert(pmm_alloc_frames_above(2,0x200000)==0x204000);
    assert(!pmm_alloc_frames_above(1,0x200000));
    frame_tags[b/4096]=PMM_FRAME_DMA;
    assert(!pmm_boot_dma_held(a,b));
    frame_tags[b/4096]=PMM_FRAME_RESERVED;
    expect_halt=true;
    if (!setjmp(trap)) {
        pmm_free_frame_range(0x200000,3);
        abort();
    }
    expect_halt=false;
    irq_restore(1);
    assert(free_count==before && pmm_boot_dma_held(a,b));
    for (unsigned i=0;i<4*4096;i++) assert(low_memory[0x100000+i]==0x59);
    free(high_page); free(low_memory);
    free(memory);
    puts("pmm-host: PASS (first-fit oracle, fragmentation, minimum bounds, reuse, poison, tags, IRQ restoration)");
}
